// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "antiderivative_factory.hpp"
#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/limits.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <functional>
#include <gmock/gmock.h>
#include <numeric>
#include <optional>
#include <ostream>
#include <utility>

namespace crv::quadrature {
namespace {

// --------------------------------------------------------------------------------------------------------------------
// hybrid tolerance check: |expected - actual| <= max(abs_floor, rel_tol * max(|expected|, |actual|))
// --------------------------------------------------------------------------------------------------------------------

template <typename scalar_t>
auto is_close(char const* expected_expression, char const* actual_expression, char const*, char const*,
    scalar_t expected, scalar_t actual, scalar_t rel_tol, scalar_t abs_floor) -> AssertionResult
{
    auto const diff = abs(expected - actual);
    auto const scale = max({abs_floor, rel_tol * abs(expected), rel_tol * abs(actual)});
    if (diff <= scale) return AssertionSuccess();
    return AssertionFailure() << expected_expression << " = " << expected << " vs " << actual_expression << " = "
                              << actual << "  (diff = " << diff << ", allowed = " << scale << ")";
}

#define EXPECT_CLOSE(expected, actual, rel_tol, abs_floor) \
    EXPECT_PRED_FORMAT4(is_close, expected, actual, rel_tol, abs_floor)

// --------------------------------------------------------------------------------------------------------------------
// shared types
// --------------------------------------------------------------------------------------------------------------------

using scalar_t = float_t;

struct integrand_t
{
    char const* name;
    std::function<scalar_t(scalar_t)> function;

    auto operator()(scalar_t x) const -> scalar_t { return function(x); }

    friend auto operator<<(std::ostream& out, integrand_t const& src) -> std::ostream& { return out << src.name; }
};

constexpr auto domain_end = scalar_t{256.0};
constexpr auto depth_limit = int_t{64};
constexpr auto empty_critical_points = std::array<scalar_t, 0>{};

// ====================================================================================================================
// smooth-integrand correctness
//
// Check reported error, analytic F and f at several points, and a reasonable segment count.
// ====================================================================================================================

struct param_t
{
    integrand_t integrand;
    integrand_t expected_antiderivative;
    int_t max_segment_count;

    friend auto operator<<(std::ostream& out, param_t const& src) -> std::ostream&
    {
        return out << "{.integrand = " << src.integrand
                   << ", .expected_antiderivative = " << src.expected_antiderivative << "}";
    }
};

struct quadrature_integration_test_t : TestWithParam<param_t>
{
    integrand_t const& integrand = GetParam().integrand;
    integrand_t const& expected_antiderivative = GetParam().expected_antiderivative;
    int_t const max_segment_count = GetParam().max_segment_count;

    static constexpr auto tolerance = scalar_t{1e-9};

    antiderivative_factory_t<scalar_t> build_antiderivative{};
};

TEST_P(quadrature_integration_test_t, matches_analytic_reference)
{
    auto const result = build_antiderivative(integrand, domain_end, tolerance, empty_critical_points);

    // construction also accepts error within the rounding noise of the area, which exceeds the tolerance for x^2
    auto const noise_floor
        = expected_antiderivative(domain_end) * construction::refinement_predicate_t<scalar_t>::relative_noise_margin;
    auto const accepted_error = max(tolerance, noise_floor);

    EXPECT_LT(result.receipt.achieved_error, accepted_error);
    EXPECT_LT(result.receipt.max_error, accepted_error);
    EXPECT_FALSE(result.receipt.refinement_limited);
    EXPECT_LE(result.antiderivative.segment_count(), max_segment_count);

    auto const& antiderivative = result.antiderivative;
    auto const input_primals
        = std::array{0.0, 0.1, 0.25, 0.5, 1.0, 5.0, 10.0, 100.0, domain_end / 3.0, domain_end / 2.0, domain_end};
    auto const input_tangent = 2.1;

    for (auto const x : input_primals)
    {
        auto const expected = jet_t<scalar_t>{expected_antiderivative(x), integrand(x) * input_tangent};
        auto const actual = antiderivative(jet_t<scalar_t>{x, input_tangent});
        EXPECT_CLOSE(expected.f, actual.f, 1e-12, 1e-14);
        EXPECT_CLOSE(expected.df, actual.df, 1e-12, 1e-14);
    }
}

param_t const smooth_integrands[] = {
    {{"1", [](scalar_t) { return 1.0; }}, {"x", [](scalar_t x) { return x; }}, 4},
    {{"x", [](scalar_t x) { return x; }}, {"(1/2)x^2", [](scalar_t x) { return x * x / 2.0; }}, 4},
    {{"x^2", [](scalar_t x) { return x * x; }}, {"(1/3)x^3", [](scalar_t x) { return x * x * x / 3.0; }}, 4},
    {{"1/(1+x)", [](scalar_t x) { return 1.0 / (1.0 + x); }}, {"log1p(x)", [](scalar_t x) { return std::log1p(x); }},
        128},
    {{"1/(1+x^2)", [](scalar_t x) { return 1.0 / (1.0 + x * x); }},
        {"atan(x)", [](scalar_t x) { return std::atan(x); }}, 128},
};
INSTANTIATE_TEST_SUITE_P(smooth_integrands, quadrature_integration_test_t, ValuesIn(smooth_integrands));

struct observed_rule_t
{
    using scalar_t = crv::float_t;
    using implementation_t = rules::gauss_kronrod_t<scalar_t>;
    using estimate_t = implementation_t::estimate_t;

    int_t* estimate_calls;

    template <typename integrand_t>
    auto estimate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> estimate_t
    {
        ++*estimate_calls;
        return implementation_t{}.estimate(left, right, integrand);
    }

    template <typename integrand_t>
    auto integrate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
    {
        return implementation_t{}.integrate(left, right, integrand);
    }

    template <typename integrand_t>
    auto average(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
    {
        return implementation_t{}.average(left, right, integrand);
    }

    auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
    {
        return implementation_t{}.resolves(left, right);
    }
};

// construction relies on the rule's own geometry classification and supplies none for it
struct unclassified_rule_t
{
    using scalar_t = crv::float_t;
    using estimate_t = observed_rule_t::estimate_t;

    auto estimate(scalar_t, scalar_t, auto const&) const -> estimate_t;
    auto integrate(scalar_t, scalar_t, auto const&) const -> scalar_t;
    auto average(scalar_t, scalar_t, auto const&) const -> scalar_t;
};
// only monotone construction requires a rule that accepts the same integrand through an observer
struct unobservable_rule_t
{
    using scalar_t = crv::float_t;
    using estimate_t = observed_rule_t::estimate_t;

    auto estimate(scalar_t, scalar_t, integrand_t const&) const -> estimate_t;
    auto integrate(scalar_t, scalar_t, integrand_t const&) const -> scalar_t;
    auto average(scalar_t, scalar_t, integrand_t const&) const -> scalar_t;
    auto resolves(scalar_t, scalar_t) const noexcept -> bool;
};
static_assert(detail::quadrature_rule_for<observed_rule_t, integrand_t, scalar_t>);
static_assert(!detail::quadrature_rule_for<unclassified_rule_t, integrand_t, scalar_t>);
static_assert(detail::quadrature_rule_for<unobservable_rule_t, integrand_t, scalar_t>);
static_assert(detail::monotone_quadrature_rule_for<observed_rule_t, integrand_t, scalar_t>);
static_assert(!detail::monotone_quadrature_rule_for<unclassified_rule_t, integrand_t, scalar_t>);
static_assert(!detail::monotone_quadrature_rule_for<unobservable_rule_t, integrand_t, scalar_t>);

TEST(antiderivative_factory_test_t, explicit_rule_instance_is_injected)
{
    auto estimate_calls = int_t{0};
    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};
    auto const integrand = integrand_t{"x", [](scalar_t x) { return x; }};
    using result_t = antiderivative_factory_t<scalar_t>::result_t<integrand_t, observed_rule_t>;

    result_t const result
        = build_antiderivative(integrand, scalar_t{1}, scalar_t{1e-9}, depth_limit, observed_rule_t{&estimate_calls});
    static_cast<void>(result);

    EXPECT_GT(estimate_calls, int_t{0});
}

// ====================================================================================================================
// adaptive refinement stress
// ====================================================================================================================

// localized bump
//
// A narrow gaussian far from the boundaries forces adaptive refinement to find a feature that a coarse uniform grid
// could skip.
TEST(quadrature_integration_adaptive_test_t, localized_bump_triggers_refinement)
{
    constexpr auto sigma = scalar_t{0.5};
    constexpr auto center = scalar_t{128.0};
    constexpr auto tolerance = scalar_t{1e-9};

    auto const bump = integrand_t{"gaussian_bump", [](scalar_t x) {
                                      auto const d = (x - center) / sigma;
                                      return std::exp(-d * d);
                                  }};

    // F(x) = (sigma * sqrt(pi) / 2) * (erf((x - center) / sigma) + erf(center / sigma)) chosen so that
    // F(0) = 0 (erf is odd, and erf(center / sigma) ~= 1 at these values)
    constexpr auto half_sqrt_pi = scalar_t{0.88622692545275794}; // sqrt(pi) / 2
    auto const analytic_antiderivative
        = [](scalar_t x) { return sigma * half_sqrt_pi * (std::erf((x - center) / sigma) + std::erf(center / sigma)); };

    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};
    auto const result = build_antiderivative(bump, domain_end, tolerance);

    EXPECT_LT(result.receipt.achieved_error, tolerance);

    // narrow feature should need many more segments than a smooth polynomial
    EXPECT_GT(result.antiderivative.segment_count(), 8);

    auto const& numeric_antiderivative = result.antiderivative;
    for (auto const x : std::array{0.0, 64.0, 120.0, 127.5, 128.0, 128.5, 136.0, 200.0, domain_end})
    {
        EXPECT_CLOSE(analytic_antiderivative(x), numeric_antiderivative(x), 1e-9, 1e-12);
    }
}

// absolute-value kink
//
// Supplying the kink as a critical point splits the function into two linear pieces, which gk15 integrates exactly.
TEST(quadrature_integration_adaptive_test_t, critical_point_tames_kink)
{
    constexpr auto kink_location = scalar_t{3.0};
    constexpr auto tolerance = scalar_t{1e-9};

    auto const kink = integrand_t{"abs(x-3)", [](scalar_t x) { return abs(x - kink_location); }};

    // F(x) on [0, max]:
    //   x <= 3 : 3x - x^2/2
    //   x >  3 : 9/2 + (x-3)^2/2
    auto const analytic_antiderivative = [](scalar_t x) {
        return x <= kink_location ? kink_location * x - x * x / scalar_t{2.0}
                                  : (kink_location * kink_location) / scalar_t{2.0}
                + (x - kink_location) * (x - kink_location) / scalar_t{2.0};
    };

    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};

    auto const blind_result = build_antiderivative(kink, domain_end, tolerance, empty_critical_points);
    auto const guided_result = build_antiderivative(kink, domain_end, tolerance, std::array{kink_location});

    EXPECT_LT(blind_result.receipt.achieved_error, tolerance);
    EXPECT_LT(guided_result.receipt.achieved_error, tolerance);

    for (auto const x : std::array{0.0, 1.0, 3.0, 5.0, 100.0, domain_end})
    {
        EXPECT_CLOSE(analytic_antiderivative(x), blind_result.antiderivative(x), 1e-9, 1e-12);
        EXPECT_CLOSE(analytic_antiderivative(x), guided_result.antiderivative(x), 1e-9, 1e-12);
    }

    // guided path is exact; blind path must refine around the kink
    EXPECT_LT(guided_result.antiderivative.segment_count(), blind_result.antiderivative.segment_count());
}

TEST(quadrature_integration_adaptive_test_t, structural_refinement_limit_returns_best_effort_with_diagnostic)
{
    auto const difficult = integrand_t{"x^40", [](scalar_t x) { return std::pow(x, 40.0); }};
    constexpr auto tolerance = scalar_t{1e-18};
    constexpr auto restrictive_depth_limit = int_t{0};

    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};
    auto const result = build_antiderivative(difficult, scalar_t{1.0}, tolerance, restrictive_depth_limit);

    EXPECT_TRUE(result.receipt.refinement_limited);
    EXPECT_GT(result.receipt.achieved_error, tolerance);
    EXPECT_EQ(result.antiderivative.segment_count(), 1);
    EXPECT_NEAR(result.antiderivative(1.0), 1.0 / 41.0, 1e-8);
}

// ====================================================================================================================
// invariants under parameter changes
// ====================================================================================================================

// changing tolerances
//
// Tighter tolerance should not increase achieved error or reduce segment count.
TEST(quadrature_integration_invariant_test_t, tighter_tolerance_shrinks_error)
{
    auto const integrand = integrand_t{"1/(1+x^2)", [](scalar_t x) { return 1.0 / (1.0 + x * x); }};

    constexpr auto tolerances = std::array{scalar_t{1e-6}, scalar_t{1e-9}, scalar_t{1e-12}};

    auto prev_error = std::numeric_limits<scalar_t>::infinity();
    auto prev_segments = int_t{0};
    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};

    for (auto const tol : tolerances)
    {
        auto const result = build_antiderivative(integrand, domain_end, tol, empty_critical_points);

        EXPECT_LT(result.receipt.achieved_error, tol);
        EXPECT_LE(result.receipt.achieved_error, prev_error);
        EXPECT_GE(result.antiderivative.segment_count(), prev_segments);

        prev_error = result.receipt.achieved_error;
        prev_segments = result.antiderivative.segment_count();
    }
}

// critical points only change layout on smooth curves
//
// Extra critical points may change segmentation, but not the integral. This also checks proportional tolerance
// allocation across seeded segments.
TEST(quadrature_integration_invariant_test_t, critical_points_do_not_bias_smooth_result)
{
    auto const integrand = integrand_t{"1/(1+x^2)", [](scalar_t x) { return 1.0 / (1.0 + x * x); }};
    constexpr auto tolerance = scalar_t{1e-12};

    auto build_antiderivative = antiderivative_factory_t<scalar_t>{};

    auto const bare_result = build_antiderivative(integrand, domain_end, tolerance, empty_critical_points);
    auto const split_result = build_antiderivative(integrand, domain_end, tolerance, std::array{32.0, 64.0, 128.0});

    auto const& bare_antiderivative = bare_result.antiderivative;
    auto const& split_antiderivative = split_result.antiderivative;

    for (auto const x : std::array{0.0, 1.0, 32.0, 64.0, 128.0, 200.0, domain_end})
    {
        EXPECT_CLOSE(bare_antiderivative(x), split_antiderivative(x), 1e-10, 1e-12);
    }
}

// Exercises the real factory and retained antiderivative with a scalar-only analytic integrand.
struct quadrature_exception_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = jet_t<scalar_t>;
    using factory_t = antiderivative_factory_t<scalar_t>;

    struct exception_t
    {
        int_t call;
        scalar_t coordinate;
        auto operator==(exception_t const&) const noexcept -> bool = default;
    };

    struct state_t
    {
        int_t calls = 0;
        std::optional<int_t> failing_call;
        std::optional<scalar_t> failing_coordinate;
    };
    state_t state{};

    struct integrand_t
    {
        state_t* state;
        scalar_t offset;

        auto operator()(scalar_t x) const -> scalar_t
        {
            ++state->calls;
            if (state->failing_call == state->calls || state->failing_coordinate == x)
            {
                throw exception_t{state->calls, x};
            }
            return offset + x;
        }
    };

    using antiderivative_t = factory_t::antiderivative_t<integrand_t>;
    static constexpr auto domain_end = scalar_t{6};
    static constexpr auto tolerance = scalar_t{1e-9};
    static constexpr auto critical_points = std::array{scalar_t{2}, scalar_t{4}};
    factory_t factory;

    auto build(scalar_t offset) -> factory_t::result_t<integrand_t>
    {
        return factory(integrand_t{&state, offset}, domain_end, tolerance, critical_points);
    }

    auto expect_valid(antiderivative_t const& antiderivative, scalar_t offset) -> void
    {
        EXPECT_EQ(antiderivative.segment_count(), 3);
        EXPECT_EQ(antiderivative.domain_end(), domain_end);
        auto const x = scalar_t{3};
        EXPECT_NEAR(antiderivative(x), offset * x + x * x / 2, 1e-12);
        EXPECT_NEAR(antiderivative.mean_integrand(x), offset + x / 2, 1e-12);
        auto const actual = antiderivative(jet_t{x, 2.0});
        EXPECT_NEAR(actual.f, offset * x + x * x / 2, 1e-12);
        EXPECT_DOUBLE_EQ(actual.df, (offset + x) * 2);
        EXPECT_DOUBLE_EQ(antiderivative.derivative(x), offset + x);
        EXPECT_NEAR(antiderivative(domain_end), offset * domain_end + domain_end * domain_end / 2, 1e-12);
    }
};

TEST_F(quadrature_exception_integration_test_t, rejects_invalid_partition_without_evaluating_and_reuses_factory)
{
    using error_t = partition_error_t<scalar_t>;
    auto const invalid_points = std::array{scalar_t{2}, scalar_t{4}, domain_end};
    EXPECT_THAT([&] { static_cast<void>(factory(integrand_t{&state, 2.0}, domain_end, tolerance, invalid_points)); },
        throws_diagnostic<error_t>(error_t{
            .reason = partition_error_reason_t::critical_point_outside_domain, .index = 2, .coordinate = domain_end}));
    EXPECT_EQ(state.calls, 0);

    expect_valid(build(5.0).antiderivative, 5.0);
}

TEST_F(quadrature_exception_integration_test_t, rejects_invalid_domain_end_without_critical_points)
{
    using error_t = partition_error_t<scalar_t>;
    EXPECT_THAT([&] { static_cast<void>(factory(integrand_t{&state, 2.0}, scalar_t{0}, tolerance)); },
        throws_diagnostic<error_t>(Field(&error_t::reason, partition_error_reason_t::domain_end_not_positive)));
    EXPECT_EQ(state.calls, 0);
}

TEST_F(quadrature_exception_integration_test_t, rejects_zero_tolerance_without_evaluating_and_reuses_factory)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    EXPECT_THAT([&] { static_cast<void>(factory(integrand_t{&state, 2.0}, domain_end, scalar_t{0}, critical_points)); },
        throws_diagnostic<error_t>(Field(&error_t::reason, adaptive_argument_error_reason_t::tolerance_not_positive)));
    EXPECT_EQ(state.calls, 0);

    expect_valid(build(5.0).antiderivative, 5.0);
}

TEST_F(quadrature_exception_integration_test_t, rejects_negative_depth_limit_without_critical_points)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    EXPECT_THAT([&] { static_cast<void>(factory(integrand_t{&state, 2.0}, domain_end, tolerance, int_t{-1})); },
        throws_diagnostic<error_t>(Field(&error_t::reason, adaptive_argument_error_reason_t::depth_limit_negative)));
    EXPECT_EQ(state.calls, 0);
}

// A segment between adjacent scalars is a valid partition, and this smooth integrand is integrated accurately there. It
// has no interior midpoint, though, so construction cannot assess that and says so.
TEST_F(quadrature_exception_integration_test_t, reports_segment_between_adjacent_scalars_and_reuses_factory)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const left = scalar_t{3};
    auto const right = std::nextafter(left, domain_end);

    EXPECT_THAT(
        [&] { static_cast<void>(factory(integrand_t{&state, 5.0}, domain_end, tolerance, std::array{left, right})); },
        throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::no_interior_midpoint, .left = left, .right = right}));

    expect_valid(build(5.0).antiderivative, 5.0);
}

struct construction_failure_case_t
{
    int_t call;
    scalar_t coordinate;
};

struct quadrature_construction_exception_integration_test_t : quadrature_exception_integration_test_t,
                                                              WithParamInterface<construction_failure_case_t>
{};

TEST_P(quadrature_construction_exception_integration_test_t, propagates_and_reuses_factory)
{
    auto const param = GetParam();
    state.failing_call = param.call;
    EXPECT_THAT(
        [&] { static_cast<void>(build(2.0)); }, Throws<exception_t>(Eq(exception_t{param.call, param.coordinate})));
    EXPECT_EQ(state.calls, param.call);

    state = {};
    auto const result = build(5.0);
    EXPECT_EQ(state.calls, 135);
    EXPECT_FALSE(result.receipt.refinement_limited);
    EXPECT_EQ(result.receipt.segment_count, 3);
    EXPECT_LT(result.receipt.achieved_error, tolerance);
    expect_valid(result.antiderivative, 5.0);
}

// Seeding visits partitions right to left, then subdivision visits them left to right. Each K15 call takes 15
// samples. The linear integrand needs no further refinement, so the first partition is accepted before call 76.
construction_failure_case_t const construction_failure_cases[] = {
    {1, 5.0}, // first coarse seed
    {16, 3.0}, // after one partition is seeded
    {46, 0.5}, // first left child estimate after all three coarse seeds
    {61, 1.5}, // first right child estimate
    {76, 2.5}, // after one accepted partition, with another still pending
};
INSTANTIATE_TEST_SUITE_P(
    construction, quadrature_construction_exception_integration_test_t, ValuesIn(construction_failure_cases));

// All failures occur after the cache has been successfully built. The midpoint of [2, 3] is a residual sample;
// its right endpoint is not sampled by K15 and is reached only through direct integrand evaluation.
enum class retained_operation_t
{
    scalar,
    jet,
    derivative,
    mean
};
struct retained_failure_case_t
{
    retained_operation_t operation;
    scalar_t input;
    scalar_t coordinate;
    int_t call;
};

struct quadrature_retained_exception_integration_test_t : quadrature_exception_integration_test_t,
                                                          WithParamInterface<retained_failure_case_t>
{};

TEST_P(quadrature_retained_exception_integration_test_t, propagates_and_reuses_antiderivative)
{
    auto const result = build(2.0);
    ASSERT_FALSE(result.receipt.refinement_limited);
    ASSERT_EQ(result.receipt.segment_count, 3);
    auto const& antiderivative = result.antiderivative;
    auto const param = GetParam();
    state.calls = 0;
    state.failing_coordinate = param.coordinate;

    EXPECT_THAT(
        [&] {
            switch (param.operation)
            {
                case retained_operation_t::scalar: antiderivative(param.input); break;
                case retained_operation_t::jet: antiderivative(jet_t{param.input, 2.0}); break;
                case retained_operation_t::derivative: antiderivative.derivative(param.input); break;
                case retained_operation_t::mean: antiderivative.mean_integrand(param.input); break;
            }
        },
        Throws<exception_t>(Eq(exception_t{param.call, param.coordinate})));
    EXPECT_EQ(state.calls, param.call);

    state = {};
    expect_valid(antiderivative, 2.0);
}

retained_failure_case_t const retained_failure_cases[] = {
    {retained_operation_t::scalar, 3.0, 2.5, 1},
    {retained_operation_t::jet, 3.0, 2.5, 1},
    {retained_operation_t::jet, 3.0, 3.0, 16},
    {retained_operation_t::derivative, 3.0, 3.0, 1},
    {retained_operation_t::mean, 0.0, 0.0, 1},
    {retained_operation_t::mean, 1.0, 0.5, 1},
    {retained_operation_t::mean, 3.0, 2.5, 1},
};
INSTANTIATE_TEST_SUITE_P(retained, quadrature_retained_exception_integration_test_t, ValuesIn(retained_failure_cases));

TEST_F(quadrature_exception_integration_test_t, cached_boundary_mean_does_not_call_integrand)
{
    auto const result = build(2.0);
    ASSERT_EQ(result.receipt.segment_count, 3);
    state.calls = 0;
    state.failing_call = 1;
    EXPECT_NEAR(result.antiderivative.mean_integrand(2.0), 3.0, 1e-12);
    EXPECT_EQ(state.calls, 0);
}

TEST_F(quadrature_exception_integration_test_t, signed_integrand_retains_negative_and_zero_means)
{
    auto const result = build(-1.0);
    ASSERT_FALSE(result.receipt.refinement_limited);
    EXPECT_NEAR(result.antiderivative.mean_integrand(0.5), -0.75, 1e-12);
    EXPECT_NEAR(result.antiderivative.mean_integrand(2.0), 0.0, 1e-12);
    EXPECT_NEAR(result.antiderivative.mean_integrand(3.0), 0.5, 1e-12);
    EXPECT_DOUBLE_EQ(result.antiderivative.derivative(1.0), 0.0);
}

// Drives invalid arithmetic through the production quadrature graph. The integrand is constant except at one
// coordinate, where a test can switch on a defect and later repair it.
struct quadrature_invalid_result_integration_test_t : Test
{
    using scalar_t = float_t;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using error_t = rule_error_t<scalar_t>;

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto tolerance = scalar_t{1e-8};
    static constexpr auto nowhere = scalar_t{-1};
    static constexpr auto samples_per_rule = int_t{15};

    struct state_t
    {
        scalar_t defect_coordinate = nowhere;
        scalar_t defect = std::numeric_limits<scalar_t>::quiet_NaN();
        int_t calls = 0;
    };
    state_t state{};

    struct integrand_t
    {
        state_t* state;

        auto operator()(scalar_t x) const -> scalar_t
        {
            ++state->calls;
            return x == state->defect_coordinate ? state->defect : scalar_t{2};
        }
    };

    factory_t factory;

    auto build() -> factory_t::result_t<integrand_t> { return factory(integrand_t{&state}, domain_end, tolerance); }

    static auto failure(rule_operation_t operation, scalar_t left, scalar_t right) -> error_t
    {
        return {.reason = rule_error_reason_t::result_not_finite, .operation = operation, .left = left, .right = right};
    }
};

struct invalid_construction_case_t
{
    char const* name;
    scalar_t defect_coordinate;
    rule_operation_t operation;
    scalar_t left;
    scalar_t right;
    int_t rule_calls;
};

struct quadrature_invalid_construction_integration_test_t : quadrature_invalid_result_integration_test_t,
                                                            WithParamInterface<invalid_construction_case_t>
{};

TEST_P(quadrature_invalid_construction_integration_test_t, stops_at_failed_rule_and_reuses_factory)
{
    auto const& param = GetParam();
    state.defect_coordinate = param.defect_coordinate;

    EXPECT_THAT([&] { static_cast<void>(build()); },
        throws_diagnostic<error_t>(failure(param.operation, param.left, param.right)));
    EXPECT_EQ(state.calls, param.rule_calls * samples_per_rule);

    state = {};
    auto const result = build();
    EXPECT_EQ(result.receipt.segment_count, 1);
    EXPECT_EQ(result.receipt.achieved_error, 0.0);
    EXPECT_DOUBLE_EQ(result.antiderivative(domain_end), 512.0);
}

// The center of each interval is sampled by no other interval below. The coarse sum at 128 was once NaN while both
// children were finite, and the result claimed zero error.
invalid_construction_case_t const invalid_construction_cases[] = {
    {"coarse_seed", 128.0, rule_operation_t::integrate, 0.0, 256.0, 1},
    {"left_child", 64.0, rule_operation_t::estimate, 0.0, 128.0, 2},
    {"right_child", 192.0, rule_operation_t::estimate, 128.0, 256.0, 3},
};
INSTANTIATE_TEST_SUITE_P(construction, quadrature_invalid_construction_integration_test_t,
    ValuesIn(invalid_construction_cases), test_name_generator_t<invalid_construction_case_t>{});

TEST_F(quadrature_invalid_result_integration_test_t, residual_integral_fails_and_antiderivative_recovers)
{
    auto const antiderivative = build().antiderivative;
    state.defect_coordinate = 1.5;
    EXPECT_THAT([&] { static_cast<void>(antiderivative(scalar_t{3})); },
        throws_diagnostic<error_t>(failure(rule_operation_t::integrate, 0.0, 3.0)));

    state = {};
    EXPECT_DOUBLE_EQ(antiderivative(scalar_t{3}), 6.0);
}

TEST_F(quadrature_invalid_result_integration_test_t, residual_mean_fails_and_antiderivative_recovers)
{
    auto const antiderivative = build().antiderivative;
    state.defect_coordinate = 1.5;
    EXPECT_THAT([&] { static_cast<void>(antiderivative.mean_integrand(3.0)); },
        throws_diagnostic<error_t>(failure(rule_operation_t::average, 0.0, 3.0)));

    state = {};
    EXPECT_DOUBLE_EQ(antiderivative.mean_integrand(3.0), 2.0);
}

// No rule samples its own bounds, so only direct evaluation can find a defect at 3 or at the origin. The rule accepts
// the residual before the jet is rejected.
struct direct_evaluation_case_t
{
    char const* name;
    antiderivative_operation_t operation;
    scalar_t input;
};

struct quadrature_direct_evaluation_integration_test_t : quadrature_invalid_result_integration_test_t,
                                                         WithParamInterface<direct_evaluation_case_t>
{
    using error_t = antiderivative_error_t<scalar_t>;

    static auto query(factory_t::antiderivative_t<integrand_t> const& antiderivative) -> scalar_t
    {
        using enum antiderivative_operation_t;
        auto const x = GetParam().input;
        switch (GetParam().operation)
        {
            case integral: return antiderivative(x);
            case jet: return tangent(antiderivative(jet_t<scalar_t>{x, 1.0}));
            case derivative: return antiderivative.derivative(x);
            case mean: return antiderivative.mean_integrand(x);
        }
        std::unreachable();
    }
};

TEST_P(quadrature_direct_evaluation_integration_test_t, fails_and_antiderivative_recovers)
{
    auto const antiderivative = build().antiderivative;
    state.defect_coordinate = GetParam().input;
    state.defect = std::numeric_limits<scalar_t>::infinity();
    EXPECT_THAT([&] { static_cast<void>(query(antiderivative)); },
        throws_diagnostic<error_t>(error_t{.reason = antiderivative_error_reason_t::integrand_not_finite,
            .operation = GetParam().operation,
            .coordinate = GetParam().input}));

    state = {};
    EXPECT_EQ(query(antiderivative), 2.0);
}

direct_evaluation_case_t const direct_evaluation_cases[] = {
    {"derivative", antiderivative_operation_t::derivative, 3.0},
    {"jet", antiderivative_operation_t::jet, 3.0},
    {"mean_at_origin", antiderivative_operation_t::mean, 0.0},
};
INSTANTIATE_TEST_SUITE_P(queries, quadrature_direct_evaluation_integration_test_t, ValuesIn(direct_evaluation_cases),
    test_name_generator_t<direct_evaluation_case_t>{});

// the cached prefix is the whole answer on a boundary, so the integrand there does not matter
TEST_F(quadrature_invalid_result_integration_test_t, cache_boundary_integral_does_not_call_integrand)
{
    auto const antiderivative = build().antiderivative;
    state.defect_coordinate = domain_end;
    state.calls = 0;

    EXPECT_DOUBLE_EQ(antiderivative(domain_end), 512.0);
    EXPECT_EQ(state.calls, 0);
}

// ====================================================================================================================
// adaptive arithmetic
//
// The production rule accepts every interval here. Only combining its finite results overflows.
// ====================================================================================================================

struct quadrature_adaptive_overflow_integration_test_t : Test
{
    using scalar_t = float_t;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using rule_t = rules::gauss_kronrod_t<scalar_t>;
    using error_t = adaptive_error_t<scalar_t>;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto critical_point = scalar_t{256};
    static constexpr auto domain_end = scalar_t{512};
    static constexpr auto tolerance = scalar_t{1e-8};
    static constexpr auto samples_per_rule = int_t{15};

    // centers of the failing parent [256, 512] and of its two children
    static constexpr auto parent_center = scalar_t{384};
    static constexpr auto left_center = scalar_t{320};
    static constexpr auto right_center = scalar_t{448};

    // G7 weighs its outermost node more than twice as heavily as K15 does, so a value there adds more error than area
    static constexpr auto outer_g7_index = 5;
    static constexpr auto child_half_width = scalar_t{64};
    static constexpr auto outer_g7_offset = rule_t::endpoint_distances[outer_g7_index] * child_half_width;

    struct spike_t
    {
        scalar_t coordinate;
        scalar_t value;
    };

    // constant apart from two isolated samples
    struct state_t
    {
        scalar_t base;
        std::array<spike_t, 2> spikes;
        int_t calls = 0;
    };

    struct integrand_t
    {
        state_t* state;

        auto operator()(scalar_t x) const -> scalar_t
        {
            ++state->calls;
            for (auto const& spike : state->spikes)
            {
                if (x == spike.coordinate) return spike.value;
            }
            return state->base;
        }
    };

    static constexpr auto nowhere = spike_t{.coordinate = -1.0, .value = 0.0};

    static auto valid() -> state_t { return {.base = 2.0, .spikes = {nowhere, nowhere}}; }

    factory_t factory;

    auto build(state_t& state, int_t depth_limit = int_t{64}) -> factory_t::result_t<integrand_t>
    {
        return factory(integrand_t{&state}, domain_end, tolerance, std::array{critical_point}, depth_limit);
    }
};

struct adaptive_overflow_case_t
{
    char const* name;
    quadrature_adaptive_overflow_integration_test_t::state_t state;
    adaptive_error_reason_t reason;
};

struct quadrature_adaptive_overflow_case_integration_test_t : quadrature_adaptive_overflow_integration_test_t,
                                                              WithParamInterface<adaptive_overflow_case_t>
{};

// [0, 256] is accepted first, so the failure interrupts a partly filled cache. Both seeds and both pairs of children
// are sampled, which shows that no rule stopped early.
TEST_P(quadrature_adaptive_overflow_case_integration_test_t, reports_operation_after_accepted_segment)
{
    auto state = GetParam().state;

    EXPECT_THAT([&] { static_cast<void>(build(state)); },
        throws_diagnostic<error_t>(error_t{.reason = GetParam().reason, .left = critical_point, .right = domain_end}));
    EXPECT_EQ(state.calls, 6 * samples_per_rule);
}

TEST_P(quadrature_adaptive_overflow_case_integration_test_t, factory_retains_nothing_from_failure)
{
    auto state = GetParam().state;
    ASSERT_ANY_THROW(static_cast<void>(build(state)));

    state = valid();
    auto const result = build(state);
    EXPECT_EQ(result.receipt,
        (factory_t::receipt_t{.requested_tolerance = tolerance,
            .achieved_error = 0.0,
            .max_error = 0.0,
            .segment_count = 2,
            .refinement_limited = false}));
    EXPECT_DOUBLE_EQ(result.antiderivative(domain_end), 1024.0);
}

auto adaptive_overflow_cases() -> std::vector<adaptive_overflow_case_t>
{
    using fixture_t = quadrature_adaptive_overflow_integration_test_t;
    auto const max_value = fixture_t::max_value;
    auto const nowhere = fixture_t::nowhere;
    auto const base = 0.9 * max_value / 256.0;

    return {
        // The parent's area is 0.9 of the largest scalar. The spike adds 0.15 more to the left child alone.
        {"area_sum_of_nonnegative_integrand",
            {.base = base, .spikes = {{{fixture_t::left_center, base + 0.0112 * max_value}, nowhere}}},
            adaptive_error_reason_t::area_sum_not_finite},
        // The combined area is 0.97 of the largest scalar, but the combined error is 1.02 of it.
        {"error_sum_of_nonnegative_integrand",
            {.base = 0.0,
                .spikes = {{{256.0 + fixture_t::outer_g7_offset, 0.12 * max_value},
                    {384.0 + fixture_t::outer_g7_offset, 0.12 * max_value}}}},
            adaptive_error_reason_t::error_sum_not_finite},
        // Opposite signs are required. The parent samples only the first spike, and its children only the second.
        {"area_difference_of_signed_integrand",
            {.base = 0.0,
                .spikes
                = {{{fixture_t::parent_center, -0.028 * max_value}, {fixture_t::right_center, 0.056 * max_value}}}},
            adaptive_error_reason_t::area_difference_not_finite},
    };
}
INSTANTIATE_TEST_SUITE_P(overflows, quadrature_adaptive_overflow_case_integration_test_t,
    ValuesIn(adaptive_overflow_cases()), test_name_generator_t<adaptive_overflow_case_t>{});

// ====================================================================================================================
// cache totals
//
// The production rule and refinement accept both [0, 256] and [256, 512]. Only adding one to the other overflows.
// ====================================================================================================================

struct cache_overflow_case_t
{
    char const* name;
    quadrature_adaptive_overflow_integration_test_t::state_t state;
    int_t depth_limit;
    antiderivative_cache_error_reason_t reason;
};

struct quadrature_cache_overflow_integration_test_t : quadrature_adaptive_overflow_integration_test_t,
                                                      WithParamInterface<cache_overflow_case_t>
{
    using error_t = antiderivative_cache_error_t<scalar_t>;
};

// Both seeds and both pairs of children are sampled, which shows that no rule or refinement stopped early.
TEST_P(quadrature_cache_overflow_integration_test_t, reports_total_after_accepted_segment)
{
    auto state = GetParam().state;

    EXPECT_THAT([&] { static_cast<void>(build(state, GetParam().depth_limit)); },
        throws_diagnostic<error_t>(error_t{.reason = GetParam().reason, .left = critical_point, .right = domain_end}));
    EXPECT_EQ(state.calls, 6 * samples_per_rule);
}

TEST_P(quadrature_cache_overflow_integration_test_t, factory_retains_nothing_from_failure)
{
    auto state = GetParam().state;
    ASSERT_ANY_THROW(static_cast<void>(build(state, GetParam().depth_limit)));

    state = valid();
    auto const result = build(state);
    EXPECT_EQ(result.receipt,
        (factory_t::receipt_t{.requested_tolerance = tolerance,
            .achieved_error = 0.0,
            .max_error = 0.0,
            .segment_count = 2,
            .refinement_limited = false}));
    EXPECT_DOUBLE_EQ(result.antiderivative(domain_end), 1024.0);
}

auto cache_overflow_cases() -> std::vector<cache_overflow_case_t>
{
    using fixture_t = quadrature_adaptive_overflow_integration_test_t;
    using reason_t = antiderivative_cache_error_reason_t;
    auto const max_value = fixture_t::max_value;
    auto const nowhere = fixture_t::nowhere;
    auto const base = 0.9 * max_value / 256.0;

    return {
        {"area_total_of_nonnegative_integrand", {.base = base, .spikes = {nowhere, nowhere}}, 64,
            reason_t::area_total_not_finite},
        {"area_total_of_negative_integrand", {.base = -base, .spikes = {nowhere, nowhere}}, 64,
            reason_t::area_total_not_finite},
        // Each segment has one spike, which adds 0.48 of the largest scalar to the area and 0.51 to the error. The
        // depth limit accepts that error rather than refining it away. Failing takes precedence over reporting limited
        // refinement, because the receipt would have no finite error to report.
        {"error_total_of_nonnegative_integrand",
            {.base = 0.0,
                .spikes = {{{0.0 + fixture_t::outer_g7_offset, 0.12 * max_value},
                    {256.0 + fixture_t::outer_g7_offset, 0.12 * max_value}}}},
            0, reason_t::error_total_not_finite},
    };
}
INSTANTIATE_TEST_SUITE_P(overflows, quadrature_cache_overflow_integration_test_t, ValuesIn(cache_overflow_cases()),
    test_name_generator_t<cache_overflow_case_t>{});

// The production rule and refinement accept both [0, 256] and [256, 512], and the running area stays finite. Only the
// compensation of the running area overflows.
struct quadrature_cache_compensation_integration_test_t : Test
{
    using scalar_t = float_t;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using rule_t = rules::gauss_kronrod_t<scalar_t>;
    using error_t = antiderivative_cache_error_t<scalar_t>;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto critical_point = scalar_t{256};
    static constexpr auto domain_end = scalar_t{512};
    static constexpr auto tolerance = scalar_t{1e-8};

    // The rule integrates this exactly over [0, 256]. Adding the largest scalar to that area rounds up by half a unit.
    static constexpr auto left_area = scalar_t{-0x1.7600f3d6a0aebp+1022};

    // Constant alone, [256, 512] would fall a unit short of the largest scalar. The spike raises the estimate of the
    // right child, [384, 512], until the children sum to exactly the largest scalar. The spike is at that child's
    // center, which the parent rule does not sample, so the parent stays finite. Its error is far below the rounding
    // noise of the area, so refinement accepts the segment. tools/compensation_overflow_spike.cpp derives these values;
    // rerun it if the production rule's arithmetic changes.
    static constexpr auto right_base = max_value / 256;
    static constexpr auto spike_coordinate = scalar_t{448};
    static constexpr auto spike_value = scalar_t{0x1.0000000000006p+1016};

    static auto integrand(scalar_t x) -> scalar_t
    {
        if (x < critical_point) return left_area / critical_point;
        return x == spike_coordinate ? spike_value : right_base;
    }

    // sums child estimates, as bisection does for the area it accepts
    static auto refined_area(scalar_t left, scalar_t right) -> scalar_t
    {
        auto const rule = rule_t{};
        auto const middle = std::midpoint(left, right);
        return rule.integrate(left, middle, &integrand) + rule.integrate(middle, right, &integrand);
    }

    factory_t factory;
};

// shows that these are the areas construction accepts, and that their running total is finite
TEST_F(quadrature_cache_compensation_integration_test_t, accepted_areas_overflow_compensation_alone)
{
    auto running_area = compensated_accumulator_t<scalar_t>{};
    running_area += refined_area(0.0, critical_point);
    running_area += refined_area(critical_point, domain_end);
    ASSERT_TRUE(std::isfinite(running_area.sum));

    EXPECT_FALSE(isfinite(running_area));
}

TEST_F(quadrature_cache_compensation_integration_test_t, rejects_total_with_overflowed_compensation)
{
    EXPECT_THAT([&] { static_cast<void>(factory(&integrand, domain_end, tolerance, std::array{critical_point})); },
        throws_diagnostic<error_t>(error_t{.reason = antiderivative_cache_error_reason_t::area_total_not_finite,
            .left = critical_point,
            .right = domain_end}));
}

// ====================================================================================================================
// retained arithmetic
//
// Construction succeeds, and every cached and residual value is finite. Only combining them in a query overflows.
// ====================================================================================================================

struct quadrature_retained_overflow_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = jet_t<scalar_t>;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using error_t = antiderivative_error_t<scalar_t>;
    using operation_t = antiderivative_operation_t;
    using reason_t = antiderivative_error_reason_t;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    // the areas are near the largest scalar, so their rounding error is too large for an ordinary tolerance
    static constexpr auto tolerance = scalar_t{1e-10} * max_value;

    // 0.4 of the largest scalar through 2, then a line that crosses zero at 4 and ends at -0.4 of it at 6
    //
    // The whole area is 0.8 of the largest scalar, but F peaks at 1.2 of it at the crossing.
    static auto peaked(scalar_t x) -> scalar_t
    {
        auto const height = scalar_t{0.4} * max_value;
        return x < scalar_t{2} ? height : height * ((scalar_t{4} - x) / scalar_t{2});
    }

    // Samples only the middle of each interval, so a mean can use the whole scalar range. The production rule sums to
    // twice the mean first. That limits a mean to about half the largest scalar, so two of them cannot be this far
    // apart.
    struct midpoint_rule_t
    {
        using scalar_t = float_t;

        struct estimate_t
        {
            scalar_t sum;
            scalar_t error;
        };

        auto average(scalar_t left, scalar_t right, auto const& integrand) const -> scalar_t
        {
            return integrand(std::midpoint(left, right));
        }

        auto integrate(scalar_t left, scalar_t right, auto const& integrand) const -> scalar_t
        {
            return average(left, right, integrand) * (right - left);
        }

        auto estimate(scalar_t left, scalar_t right, auto const& integrand) const -> estimate_t
        {
            return {.sum = integrate(left, right, integrand), .error = 0.0};
        }

        // its only sample must lie strictly inside the interval
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
        {
            auto const midpoint = std::midpoint(left, right);
            return midpoint != left && midpoint != right;
        }
    };

    static auto signed_step(scalar_t x) -> scalar_t { return x < scalar_t{1} ? -0.9 * max_value : 0.9 * max_value; }

    static auto fails_with(reason_t reason, operation_t operation, scalar_t x)
    {
        return throws_diagnostic<error_t>(error_t{.reason = reason, .operation = operation, .coordinate = x});
    }

    factory_t factory;
};

TEST_F(quadrature_retained_overflow_integration_test_t, integral_fails_at_peak_and_succeeds_around_it)
{
    auto const result = factory(&peaked, scalar_t{6}, tolerance, std::array{scalar_t{2}});
    ASSERT_EQ(result.receipt.segment_count, 2);
    auto const& antiderivative = result.antiderivative;

    EXPECT_THAT([&] { static_cast<void>(antiderivative(4.0)); },
        fails_with(reason_t::integral_not_finite, operation_t::integral, 4.0));

    EXPECT_DOUBLE_EQ(antiderivative(2.5) / max_value, 0.975);
    EXPECT_NEAR(antiderivative(6.0) / max_value, 0.8, 1e-10);
}

// The exact mean at 1.5 is -0.3 of the largest scalar. It lies between the means on either side of the step, which are
// both finite, but their difference is not.
TEST_F(quadrature_retained_overflow_integration_test_t, mean_fails_after_sign_change_and_succeeds_before_it)
{
    auto const antiderivative
        = factory(&signed_step, scalar_t{2}, tolerance, std::array{scalar_t{1}}, depth_limit, midpoint_rule_t{})
              .antiderivative;

    EXPECT_THAT([&] { static_cast<void>(antiderivative.mean_integrand(1.5)); },
        fails_with(reason_t::mean_not_finite, operation_t::mean, 1.5));

    EXPECT_DOUBLE_EQ(antiderivative.mean_integrand(0.5) / max_value, -0.9);
    EXPECT_DOUBLE_EQ(antiderivative.mean_integrand(1.0) / max_value, -0.9);
}

// this is nearly the largest step that the production rule accepts
TEST_F(quadrature_retained_overflow_integration_test_t, production_mean_survives_sign_change)
{
    auto const step = [](scalar_t x) { return (x < scalar_t{1} ? -0.49 : 0.49) * max_value; };
    auto const antiderivative = factory(step, scalar_t{2}, tolerance, std::array{scalar_t{1}}).antiderivative;

    EXPECT_NEAR(antiderivative.mean_integrand(1.5) / max_value, -0.49 / 3, 1e-12);
}

TEST_F(quadrature_retained_overflow_integration_test_t, jet_fails_for_large_tangent_and_succeeds_for_small_one)
{
    auto const antiderivative = factory([](scalar_t x) { return x; }, scalar_t{4}, scalar_t{1e-9}).antiderivative;

    EXPECT_THAT([&] { static_cast<void>(antiderivative(jet_t{3.0, 0.5 * max_value})); },
        fails_with(reason_t::tangent_not_finite, operation_t::jet, 3.0));

    EXPECT_DOUBLE_EQ(tangent(antiderivative(jet_t{3.0, 0.25 * max_value})), 0.75 * max_value);
}

// A substituted rule need not check its own results, so construction must.
struct quadrature_unchecked_rule_integration_test_t : Test
{
    using scalar_t = float_t;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using error_t = adaptive_error_t<scalar_t>;

    struct unchecked_rule_t
    {
        using scalar_t = float_t;

        struct estimate_t
        {
            scalar_t sum;
            scalar_t error;
        };

        estimate_t result;

        auto estimate(scalar_t, scalar_t, auto const&) const -> estimate_t { return result; }
        auto integrate(scalar_t, scalar_t, auto const&) const -> scalar_t { return scalar_t{2} * result.sum; }
        auto average(scalar_t, scalar_t, auto const&) const -> scalar_t { return result.sum; }

        // classifies like the production rule, so only the substituted results are invalid
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
        {
            return rules::gauss_kronrod_t<scalar_t>{}.resolves(left, right);
        }
    };

    static auto integrand(scalar_t x) -> scalar_t { return x; }

    static auto build(unchecked_rule_t::estimate_t result) -> void
    {
        static_cast<void>(
            factory_t{}(&integrand, scalar_t{8}, scalar_t{1e-8}, int_t{64}, unchecked_rule_t{.result = result}));
    }
};

TEST_F(quadrature_unchecked_rule_integration_test_t, rejects_coarse_area)
{
    EXPECT_THAT([] { build({std::numeric_limits<scalar_t>::quiet_NaN(), 0.0}); },
        throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::coarse_area_not_finite, .left = 0.0, .right = 8.0}));
}

// The children's areas match the coarse area exactly, so only the error itself shows that something is wrong.
TEST_F(quadrature_unchecked_rule_integration_test_t, rejects_child_error)
{
    EXPECT_THAT([] { build({1.0, std::numeric_limits<scalar_t>::quiet_NaN()}); },
        throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::child_error_not_finite, .left = 0.0, .right = 4.0}));
}

} // namespace
} // namespace crv::quadrature
