// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/math/abs.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/spline/validator.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using base_policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;

// use a finer test-only refinement floor
//
// Production min_width is coarser than these near-zero probes. Tightening it here isolates gain-space AMR and fixed
// representation error from the production stopping policy.
struct policy_t : base_policy_t
{
    static constexpr auto log2_min_width = -44;
    using subdivision_geometry_classifier_t
        = crv::spline::subdivision_geometry_classifier_t<x_t, log2_min_width, log2_min_width_ratio>;
    using refiner_t = crv::spline::refiner_t<typestates_t::unrefined_t, subdivider_t, approximation_assessor_t,
        subdivision_geometry_classifier_t, max_segment_count>;
    using spline_generator_t = crv::spline::spline_generator_t<scalar_t, x_t, spline_t, typestates_t, refinement_pool_t,
        refinement_pool_seeder_t, refiner_t, assembler_t>;
};

// use the anticipated optional refinement floor, 2^-16
//
// Production defaults are unchanged. Shared by the fixtures that compare optional and mandatory refinement under it.
struct prospective_floor_policy_t : base_policy_t
{
    static constexpr auto log2_min_width = -16;
    using subdivision_geometry_classifier_t
        = crv::spline::subdivision_geometry_classifier_t<x_t, log2_min_width, log2_min_width_ratio>;
    using refiner_t = crv::spline::refiner_t<typestates_t::unrefined_t, subdivider_t, approximation_assessor_t,
        subdivision_geometry_classifier_t, max_segment_count>;
    using spline_generator_t = crv::spline::spline_generator_t<scalar_t, x_t, spline_t, typestates_t, refinement_pool_t,
        refinement_pool_seeder_t, refiner_t, assembler_t>;
};

using x_t = policy_t::x_t;
using y_t = policy_t::y_t;
using spline_factory_t = spline_factory_t<policy_t, spline_generator_factory_t<policy_t>>;
using spline_t = spline_factory_t::spline_t;

// a valid final segment does not establish the arithmetic safety of its supplied tangent
constexpr auto tangent_sum_overflow_spline = [] {
    auto spline = spline_t{};
    auto keys = std::array<x_t, policy_t::segment_locator_t::total_key_count>{};
    keys.fill(policy_t::domain_end_fixed);
    spline.segment_locator = policy_t::segment_locator_t{keys, policy_t::domain_end_fixed, 1};
    spline.segments[0] = policy_t::segment_t{policy_t::segment_packer_t{}(policy_t::unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = policy_t::y_limit_value, .shift = -y_t::frac_bits},
        .g0 = policy_t::y_limit_fixed,
    })};
    spline.extend_final_tangent = {
        .slope = {.significand = 64, .shift = 0},
        .y0 = policy_t::y_limit_fixed,
        .x_max_delta = x_t{1},
    };
    return spline;
}();
constexpr auto segment_validator
    = policy_t::segment_validator_t{.propagate = {.shifter = policy_t::bounds_shifter_t{}}};
constexpr auto validate_encoded_spline
    = spline_validator_t<spline_t, policy_t::segment_locator_validator_t, policy_t::segment_validator_t>{
        .validate_segment_locator = {}, .validate_segment = segment_validator};
static_assert(validate_encoded_spline(tangent_sum_overflow_spline).error == spline_validation_error_t::tangent);

// runtime validation enforces representation safety, not the hosted gain limit
constexpr auto representable_tangent_spline = [] {
    auto spline = tangent_sum_overflow_spline;
    spline.extend_final_tangent.slope.significand = 32;
    return spline;
}();
static_assert(validate_encoded_spline(representable_tangent_spline));

auto evaluate_spline(spline_t const& spline, x_t x) noexcept -> y_t
{
    auto hint = spline_t::hint_t{};
    return spline.evaluate(x, hint);
}

struct fractional_power_t
{
    scalar_t alpha;

    auto operator()(scalar_t x) const noexcept -> scalar_t { return std::pow(x, alpha); }

    auto operator()(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
    {
        auto const f = std::pow(x.f, alpha);
        auto const df = alpha * std::pow(x.f, alpha - 1.0) * x.df;
        return {f, df};
    }
};

auto expect_all_segments_safe(spline_t const& spline) -> void
{
    auto const validate_segment = segment_validator;
    auto const& locator = spline.segment_locator;
    auto const segment_count = locator.segment_count();
    ASSERT_GT(segment_count, 0);

    for (auto segment_index = int_t{0}; segment_index < segment_count; ++segment_index)
    {
        auto const left = locator.segment_origin(segment_index);
        auto const right = locator.segment_end(segment_index);
        EXPECT_TRUE(validate_segment(spline.segments[segment_index], right - left, left))
            << "segment=" << segment_index << " left_raw=" << left.value << " right_raw=" << right.value;
    }
}

template <typename target_t> auto build_spline(target_t const& target) -> spline_t
{
    auto spline = spline_t{};
    auto critical_points = std::vector<x_t>{to_fixed<x_t>(7.123456789), to_fixed<x_t>(31.0000003)};
    auto const result = spline_factory_t{}(spline, target, policy_t::spline_gain_tolerance, std::move(critical_points));
    EXPECT_TRUE(result);
    if (result)
    {
        expect_all_segments_safe(spline);
        auto const validate_spline = spline_validator_t<spline_t, typename spline_t::segment_locator_t::validator_t,
            policy_t::segment_validator_t>{.validate_segment_locator = {}, .validate_segment = segment_validator};
        EXPECT_TRUE(validate_spline(spline));
    }
    return spline;
}

template <typename target_t>
auto expect_gain_matches_target(spline_t const& spline, target_t const& target, scalar_t tolerance) -> void
{
    auto const xs = std::array{
        x_t{0},
        x_t::literal(1),
        to_fixed<x_t>(std::ldexp(scalar_t{1}, -40)),
        to_fixed<x_t>(std::ldexp(scalar_t{1}, -32)),
        to_fixed<x_t>(std::ldexp(scalar_t{1}, -24)),
        to_fixed<x_t>(std::ldexp(scalar_t{1}, -16)),
        to_fixed<x_t>(scalar_t{1e-3}),
        to_fixed<x_t>(scalar_t{0.25}),
        x_t{1},
        x_t{16},
        x_t{255},
    };

    for (auto const x : xs)
    {
        auto const x_real = from_fixed<scalar_t>(x);
        auto const expected = target.gain(x_real);
        auto const actual = from_fixed<scalar_t>(evaluate_spline(spline, x));
        EXPECT_NEAR(actual, expected, tolerance * std::max(std::abs(expected), scalar_t{1})) << "x=" << x_real;
    }
}

struct spline_fixed_residual_integration_test_t : Test
{
    static constexpr auto quantum = x_t::literal(1);

    struct target_t
    {
        auto gain(scalar_t x) const noexcept -> scalar_t { return 1.0 + x / from_fixed<scalar_t>(quantum) * 0.125; }
    };
};

TEST_F(spline_fixed_residual_integration_test_t, exact_one_quantum_linear_gain_has_zero_residual)
{
    auto const unpacked = policy_t::unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = to_fixed<y_t>(0.125).value, .shift = 0},
        .b = {.significand = to_fixed<y_t>(1.0).value, .shift = 0},
        .g0 = y_t{0},
    };
    auto const segment = policy_t::segment_t{policy_t::segment_packer_t{}(unpacked)};
    ASSERT_TRUE(segment_validator(segment, quantum, x_t{0}));
    auto const approximant = policy_t::approximant_t{segment, x_t{0}};

    EXPECT_EQ(policy_t::residual_estimator_t{}(target_t{}, approximant, x_t{0}, x_t{0}, quantum).metric_error, 0.0);
}

TEST_F(spline_fixed_residual_integration_test_t, measures_closed_endpoint_error_of_packed_segment)
{
    struct linear_target_t
    {
        auto gain(scalar_t x) const noexcept -> scalar_t { return 1.0 + x * 0.125; }
    };
    auto const unpacked = policy_t::unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = to_fixed<y_t>(1.0).value, .shift = 0},
        .g0 = y_t{0},
    };
    auto const segment = policy_t::segment_t{policy_t::segment_packer_t{}(unpacked)};
    ASSERT_TRUE(segment_validator(segment, x_t{1}, x_t{0}));
    auto const approximant = policy_t::approximant_t{segment, x_t{0}};

    EXPECT_EQ(policy_t::residual_estimator_t{}(linear_target_t{}, approximant, x_t{0}, to_fixed<x_t>(0.5), x_t{1})
                  .metric_error,
        0.125);
}

TEST(spline_factory_integration_test, gain_authored_fractional_power_returns_gain_without_near_zero_transfer_division)
{
    auto const target = target::gain_curve_target_t{fractional_power_t{.alpha = 0.5}};
    auto const spline = build_spline(target);

    expect_gain_matches_target(spline, target, scalar_t{1.5} * policy_t::spline_gain_tolerance);
}

TEST(spline_factory_integration_test, sensitivity_authored_fractional_power_returns_conditioned_induced_gain)
{
    auto const alpha = scalar_t{0.5};
    auto const curve = fractional_power_t{.alpha = alpha};
    auto const built_target
        = target::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = quadrature::antiderivative_factory_t<scalar_t>{},
            .gain_tolerance = policy_t::target_policy_t::sensitivity_gain_tolerance,
            .depth_limit = policy_t::target_policy_t::sensitivity_depth_limit,
        }(curve, scalar_t{policy_t::domain_end});
    ASSERT_FALSE(built_target.refinement_limited);

    auto const spline = build_spline(built_target.target);
    expect_gain_matches_target(spline, built_target.target, scalar_t{1.5} * policy_t::spline_gain_tolerance);

    // conditioned target has analytic mean gain x^alpha/(alpha+1)
    for (auto const x :
        std::array{std::ldexp(scalar_t{1}, -40), std::ldexp(scalar_t{1}, -24), scalar_t{1}, scalar_t{16}})
    {
        EXPECT_NEAR(built_target.target.gain(x), std::pow(x, alpha) / (alpha + 1.0), 1e-10);
    }
}

struct monotone_sensitivity_curve_target_integration_test_t : Test
{
    using factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    target::monotone_sensitivity_curve_target_builder_t<factory_t> const build_target{
        .build_antiderivative = factory_t{},
        .gain_tolerance = policy_t::target_policy_t::sensitivity_gain_tolerance,
        .first_query = policy_t::target_policy_t::sensitivity_first_query,
        .depth_limit = policy_t::target_policy_t::sensitivity_depth_limit,
    };
};

// The slope at the origin is infinite, so the interval touching 0 never meets a tolerance proportional to its width.
TEST_F(monotone_sensitivity_curve_target_integration_test_t, resolves_fractional_power_from_first_query)
{
    auto const alpha = scalar_t{0.5};
    auto const result = build_target(fractional_power_t{.alpha = alpha}, scalar_t{policy_t::domain_end});

    EXPECT_FALSE(result.refinement_limited);
    for (auto const x :
        {policy_t::target_policy_t::sensitivity_first_query, 0x1p-40, 0x1p-24, 0x1p-16, 1.0, 16.0, 256.0})
    {
        EXPECT_NEAR(result.target.gain(x), std::pow(x, alpha) / (alpha + 1.0),
            policy_t::target_policy_t::sensitivity_gain_tolerance);
    }
}

TEST(sensitivity_curve_target_integration_test,
    power_law_gain_and_transfer_remain_conditioned_below_spline_refinement_scale)
{
    auto const alpha = scalar_t{0.5};
    auto const curve = fractional_power_t{.alpha = alpha};
    auto constexpr domain_end = scalar_t{256};
    auto constexpr gain_tolerance = scalar_t{1e-9};
    auto constexpr depth_limit = int_t{64};

    auto const build_target
        = target::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = quadrature::antiderivative_factory_t<scalar_t>{},
            .gain_tolerance = gain_tolerance,
            .depth_limit = depth_limit,
        };
    auto const result = build_target(curve, domain_end);
    auto const& target = result.target;

    EXPECT_FALSE(result.refinement_limited);

    auto const xs = std::array{
        scalar_t{0},
        std::ldexp(scalar_t{1}, -50),
        std::ldexp(scalar_t{1}, -40),
        std::ldexp(scalar_t{1}, -32),
        std::ldexp(scalar_t{1}, -24),
        std::ldexp(scalar_t{1}, -16),
        scalar_t{1e-3},
        scalar_t{0.25},
        scalar_t{1},
        scalar_t{16},
    };

    for (auto const x : xs)
    {
        auto const sensitivity = curve(x);
        auto const expected_gain = sensitivity / (alpha + 1.0);
        auto const expected_transfer = x * expected_gain;
        auto const actual_gain = target.gain(x);
        auto const actual_transfer = target.transfer(x);

        EXPECT_LE(abs(expected_gain - actual_gain), gain_tolerance)
            << "x=" << x << ", expected gain=" << expected_gain << ", actual gain=" << actual_gain;

        auto const transfer_rounding = scalar_t{8} * std::numeric_limits<scalar_t>::epsilon() * abs(expected_transfer);
        EXPECT_LE(abs(expected_transfer - actual_transfer), x * gain_tolerance + transfer_rounding)
            << "x=" << x << ", expected transfer=" << expected_transfer << ", actual transfer=" << actual_transfer;
        EXPECT_DOUBLE_EQ(x * actual_gain, actual_transfer);

        auto const input_tangent = scalar_t{1.75};
        auto const actual_jet = target.transfer(jet_t<scalar_t>{x, input_tangent});
        EXPECT_DOUBLE_EQ(actual_transfer, actual_jet.f);
        EXPECT_DOUBLE_EQ(sensitivity * input_tangent, actual_jet.df);
    }
}

// Uses the real antiderivative and cache. The cached total is the largest finite value, and its mean over [0, 3] rounds
// up, so multiplying the mean by 3 again overflows. Production quadrature can reach the same total for curves near the
// range limit, but which ones depends on how its rule rounds. Writing the cache by hand leaves only IEEE division and
// multiplication.
struct sensitivity_curve_target_rounding_test_t : Test
{
    struct integrand_t
    {
        auto operator()(scalar_t) const -> scalar_t { return scalar_t{1}; }
    };

    using factory_t = quadrature::antiderivative_factory_t<scalar_t>;
    using antiderivative_t = factory_t::antiderivative_t<integrand_t>;
    using cache_t = antiderivative_t::cache_t;
    using integral_t = antiderivative_t::integral_t;
    using error_t = target::curve_target_error_t<scalar_t>;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    target::sensitivity_curve_target_t<antiderivative_t> const sut{
        antiderivative_t{integral_t{integrand_t{}, {}}, cache_t{{0.0, 3.0}, {0.0, max_value}}}};
};

TEST_F(sensitivity_curve_target_rounding_test_t, cached_mean_is_finite)
{
    EXPECT_EQ(sut.gain(3.0), max_value / 3.0);
}

TEST_F(sensitivity_curve_target_rounding_test_t, scalar_transfer_overflow_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(sut.transfer(3.0)); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer,
            .coordinate = 3.0}));
}

TEST_F(sensitivity_curve_target_rounding_test_t, jet_transfer_overflow_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(sut.transfer(jet_t<scalar_t>{3.0, 1.0})); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 3.0}));
}

TEST(spline_factory_integration_test, knot_ownership_and_tail_are_continuous_in_gain_space)
{
    auto const target = target::gain_curve_target_t{fractional_power_t{.alpha = 0.5}};
    auto const spline = build_spline(target);
    auto const knot = to_fixed<x_t>(scalar_t{7.123456789});
    auto const before = x_t::literal(knot.value - 1);
    auto const after = x_t::literal(knot.value + 1);

    auto const before_location = spline.segment_locator.locate(before);
    auto const at_location = spline.segment_locator.locate(knot);
    auto const after_location = spline.segment_locator.locate(after);
    EXPECT_LT(before_location.origin, knot);
    EXPECT_EQ(at_location.origin, knot);
    EXPECT_EQ(after_location.origin, knot);

    // probe both sides of the knot
    //
    // The exact knot belongs to the right segment, where x == x0 returns its directly quantized g0.
    auto const left_before = spline.segments[before_location.index](before, before_location.origin);
    auto const left_at_knot = spline.segments[before_location.index](knot, before_location.origin);
    auto const right_at_knot = spline.segments[at_location.index](knot, at_location.origin);
    auto const right_after = spline.segments[after_location.index](after, after_location.origin);
    EXPECT_EQ(evaluate_spline(spline, before), left_before);
    EXPECT_EQ(evaluate_spline(spline, knot), right_at_knot);
    EXPECT_EQ(evaluate_spline(spline, after), right_after);

    auto const knot_gain = target.gain(from_fixed<scalar_t>(knot));
    EXPECT_NEAR(from_fixed<scalar_t>(left_at_knot), knot_gain, 3e-6);
    EXPECT_NEAR(from_fixed<scalar_t>(right_at_knot), knot_gain, 3e-6);

    auto const x_max = x_t{policy_t::domain_end};
    auto const inside = x_t::literal(x_max.value - 1);
    auto const final_location = spline.segment_locator.locate(inside);
    auto const fixed_endpoint = spline.segments[final_location.index](x_max, final_location.origin);

    EXPECT_EQ(spline.extend_final_tangent.y0, fixed_endpoint);
    EXPECT_EQ(evaluate_spline(spline, x_max), fixed_endpoint);

    auto const first_beyond = x_t::literal(x_max.value + 1);
    EXPECT_EQ(evaluate_spline(spline, first_beyond), spline.extend_final_tangent(x_t::literal(1)));
}

struct spline_generator_reuse_integration_test_t : Test
{
    using policy_t = base_policy_t;
    using scalar_t = policy_t::scalar_t;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using spline_t = policy_t::spline_t;
    using critical_points_t = policy_t::spline_generator_t::critical_points_t;
    using error_t = spline_construction_error_t<x_t>;
    using segment_locator_t = policy_t::segment_locator_t;
    using keys_t = std::array<x_t, segment_locator_t::total_key_count>;

    // Assembly commits only after preparation. Its production writes cannot throw.
    static_assert(std::is_nothrow_copy_assignable_v<policy_t::segment_t>);
    static_assert(std::is_nothrow_constructible_v<segment_locator_t, keys_t const&, x_t, int_t>);
    static_assert(std::is_nothrow_move_assignable_v<segment_locator_t>);
    static_assert(std::is_nothrow_copy_assignable_v<policy_t::extended_tangent_t>);
    static_assert(std::is_nothrow_destructible_v<policy_t::interval_t>);

    struct target_t
    {
        scalar_t value;

        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return value; }
        constexpr auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t> { return value * x; }
    };

    spline_t spline;
    target_t const initial_target{2};
    target_t const retry_target{3};
    critical_points_t const initial_points{x_t{3}};
    critical_points_t const retry_points{x_t{11}, x_t{19}};

    // checks the published geometry and gain, including the final tangent continuation
    auto expect_published(target_t const& target, critical_points_t const& points) -> void
    {
        auto const& locator = spline.segment_locator;
        ASSERT_EQ(locator.segment_count(), int_cast<int_t>(points.size()) + 1);
        EXPECT_EQ(locator.x_max(), policy_t::domain_end_fixed);
        EXPECT_TRUE(validate_encoded_spline(spline));
        auto const expected_gain = to_fixed<y_t>(target.value);
        EXPECT_EQ(evaluate_spline(spline, x_t{0}), expected_gain);
        for (auto i = int_t{0}; i < int_cast<int_t>(points.size()); ++i)
        {
            EXPECT_EQ(locator.segment_end(i), points[i]);
            EXPECT_EQ(locator.segment_origin(i + 1), points[i]);
            EXPECT_EQ(evaluate_spline(spline, points[i]), expected_gain);
        }
        EXPECT_EQ(evaluate_spline(spline, policy_t::domain_end_fixed), expected_gain);
        EXPECT_EQ(evaluate_spline(spline, policy_t::domain_end_fixed + x_t{1}), expected_gain);
    }

    // compares the destination through its existing representation interfaces
    auto expect_preserved(spline_t const& original) -> void
    {
        auto const& locator = spline.segment_locator;
        auto const& original_locator = original.segment_locator;
        ASSERT_EQ(locator.segment_count(), original_locator.segment_count());
        EXPECT_EQ(locator.x_max(), original_locator.x_max());
        for (auto i = int_t{0}; i < locator.segment_count(); ++i)
        {
            EXPECT_EQ(locator.segment_origin(i), original_locator.segment_origin(i));
            EXPECT_EQ(locator.segment_end(i), original_locator.segment_end(i));
        }
        for (auto i = int_t{0}; i < spline_t::max_segment_count; ++i)
        {
            EXPECT_EQ(spline.segments[i].unpacked_segment(), original.segments[i].unpacked_segment());
        }
        EXPECT_EQ(spline.extend_final_tangent.slope, original.extend_final_tangent.slope);
        EXPECT_EQ(spline.extend_final_tangent.y0, original.extend_final_tangent.y0);
        EXPECT_EQ(spline.extend_final_tangent.x_max_delta, original.extend_final_tangent.x_max_delta);
        EXPECT_TRUE(validate_encoded_spline(spline));
    }
};

TEST_F(spline_generator_reuse_integration_test_t, reuses_real_generator_after_gain_anchor_failure)
{
    auto generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    expect_published(initial_target, initial_points);
    auto const original = spline;

    // The first interval has no nonzero gain anchor. The second interval fails after the first was seeded.
    auto const failure_target = target_t{2048};
    auto const result = generator(spline, failure_target, {x_t{1}});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{.reason = spline_construction_error_reason_t::gain_anchor_not_representable,
            .left = x_t{1},
            .right = policy_t::domain_end_fixed}));
    expect_preserved(original);

    ASSERT_TRUE(generator(spline, retry_target, retry_points));
    expect_published(retry_target, retry_points);
}

// The transfer is finite at every sample, but its Hermite coefficients are not. The interval before the knot has
// already been seeded, so the workspace holds a partial result when construction stops.
TEST_F(spline_generator_reuse_integration_test_t, reuses_real_generator_after_polynomial_failure)
{
    using polynomial_error_t = segment_polynomial_error_t<scalar_t, x_t>;

    auto generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    auto const original = spline;

    auto const failure_target = target_t{std::numeric_limits<scalar_t>::max() / (2 * policy_t::domain_end)};
    EXPECT_THAT([&] { static_cast<void>(generator(spline, failure_target, {x_t{8}})); },
        throws_diagnostic<polynomial_error_t>(polynomial_error_t{
            .reason = segment_polynomial_error_reason_t::normalized_coefficient_not_finite,
            .degree = 2,
            .left = x_t{8},
            .right = policy_t::domain_end_fixed,
        }));
    expect_preserved(original);

    ASSERT_TRUE(generator(spline, retry_target, retry_points));
    expect_published(retry_target, retry_points);
}

// The gain is finite everywhere but spikes near the scalar limit at one residual node of the second seed interval. The
// transfer is never sampled there, so the segment is ordinary, and the interval's midpoint weight exceeds one. The
// first interval has already been seeded when the weighted error overflows.
TEST_F(spline_generator_reuse_integration_test_t, reuses_real_generator_after_weighted_overflow)
{
    struct spiked_target_t
    {
        scalar_t spike_coordinate;

        constexpr auto gain(scalar_t x) const noexcept -> scalar_t
        {
            return x == spike_coordinate ? scalar_t{0.9} * std::numeric_limits<scalar_t>::max() : scalar_t{2};
        }
        constexpr auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t> { return scalar_t{2} * x; }
    };

    using residual_error_t = residual_error_t<scalar_t, x_t>;
    auto const left = x_t{1} >> 3;
    auto const right = x_t{3} >> 3;
    auto const node = left + to_fixed<x_t>(policy_t::node_generator_t{}()[0] * from_fixed<scalar_t>(right - left));

    auto generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    auto const original = spline;

    EXPECT_THAT(
        [&] { static_cast<void>(generator(spline, spiked_target_t{from_fixed<scalar_t>(node)}, {left, right})); },
        throws_diagnostic<residual_error_t>(residual_error_t{
            .reason = residual_error_reason_t::weighted_error_not_finite,
            .left = left,
            .right = right,
            .sample = left + ((right - left) >> 1),
            .value = std::numeric_limits<scalar_t>::infinity(),
        }));
    expect_preserved(original);

    ASSERT_TRUE(generator(spline, retry_target, retry_points));
    expect_published(retry_target, retry_points);
}

// The parent [0, 1/4] is measured normally, but a small finite mismatch at one of its residual nodes asks for optional
// subdivision. The left child then samples a spike that the parent never saw, so the overflow happens while a refined
// child is being built, before the parent is replaced.
TEST_F(spline_generator_reuse_integration_test_t, reuses_real_generator_after_weighted_overflow_in_refined_child)
{
    struct refined_spike_target_t
    {
        scalar_t mismatch_coordinate;
        scalar_t spike_coordinate;

        constexpr auto gain(scalar_t x) const noexcept -> scalar_t
        {
            if (x == spike_coordinate) return scalar_t{0.9} * std::numeric_limits<scalar_t>::max();
            if (x == mismatch_coordinate) return scalar_t{2.001};
            return scalar_t{2};
        }
        constexpr auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t> { return scalar_t{2} * x; }
    };

    using residual_error_t = residual_error_t<scalar_t, x_t>;
    auto const first_node = [](x_t left, x_t right) {
        return left + to_fixed<x_t>(policy_t::node_generator_t{}()[0] * from_fixed<scalar_t>(right - left));
    };
    auto const parent_right = x_t{1} >> 2;
    auto const child_right = x_t{1} >> 3;
    auto const target = refined_spike_target_t{
        from_fixed<scalar_t>(first_node(x_t{0}, parent_right)), from_fixed<scalar_t>(first_node(x_t{0}, child_right))};

    auto generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    auto const original = spline;

    EXPECT_THAT([&] { static_cast<void>(generator(spline, target, {parent_right})); },
        throws_diagnostic<residual_error_t>(residual_error_t{
            .reason = residual_error_reason_t::weighted_error_not_finite,
            .left = x_t{0},
            .right = child_right,
            .sample = child_right >> 1,
            .value = std::numeric_limits<scalar_t>::infinity(),
        }));
    expect_preserved(original);

    ASSERT_TRUE(generator(spline, retry_target, retry_points));
    expect_published(retry_target, retry_points);
}

struct invalid_spline_tolerance_case_t
{
    char const* name;
    scalar_t tolerance;
};

// the real factory admits the tolerance before a generator exists, so the target is never sampled
struct spline_factory_tolerance_integration_test_t : spline_generator_reuse_integration_test_t,
                                                     WithParamInterface<invalid_spline_tolerance_case_t>
{
    using tolerance_error_t = spline_tolerance_error_t<scalar_t>;

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(scalar_t, gain, (scalar_t), (const));
        MOCK_METHOD(jet_t<scalar_t>, transfer, (jet_t<scalar_t>), (const));
    };
    StrictMock<mock_target_t> mock_target;
};

TEST_P(spline_factory_tolerance_integration_test_t, rejects_before_sampling_and_preserves_destination)
{
    ASSERT_TRUE(spline_factory_t{}(spline, initial_target, policy_t::spline_gain_tolerance, initial_points));
    auto const original = spline;

    EXPECT_THAT(
        [&] { static_cast<void>(spline_factory_t{}(spline, mock_target, GetParam().tolerance, initial_points)); },
        throws_diagnostic<tolerance_error_t>(_));
    expect_preserved(original);
}

invalid_spline_tolerance_case_t const invalid_spline_tolerance_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN()},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity()},
    {"negative", -policy_t::spline_gain_tolerance},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, spline_factory_tolerance_integration_test_t, ValuesIn(invalid_spline_tolerance_cases),
    test_name_generator_t<invalid_spline_tolerance_case_t>{});

TEST_F(spline_generator_reuse_integration_test_t, zero_tolerance_builds_valid_spline)
{
    ASSERT_TRUE(spline_factory_t{}(spline, initial_target, scalar_t{0}, initial_points));
    expect_published(initial_target, initial_points);
}

struct spline_generator_seed_admission_integration_test_t : spline_generator_reuse_integration_test_t
{
    static constexpr auto max_segment_count = int_t{policy_t::max_segment_count};

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(scalar_t, gain, (scalar_t), (const));
        MOCK_METHOD(jet_t<scalar_t>, transfer, (jet_t<scalar_t>), (const));
    };
    StrictMock<mock_target_t> mock_target;

    policy_t::spline_generator_t generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);

    // splits the start of the domain into intervals of width 1/2, giving interval_count intervals in total
    static auto partition(int_t interval_count) -> critical_points_t
    {
        auto result = critical_points_t{};
        for (auto i = int_t{1}; i < interval_count; ++i) result.push_back(x_t{i} >> 1);
        return result;
    }

    // fails one request on a used generator, then checks the destination and the next request
    auto expect_rejected(critical_points_t const& points, error_t const& error) -> void
    {
        ASSERT_TRUE(generator(spline, initial_target, initial_points));
        auto const original = spline;

        auto const result = generator(spline, mock_target, points);

        ASSERT_FALSE(result);
        EXPECT_EQ(result.error(), error);
        EXPECT_EQ(spline, original);
        ASSERT_TRUE(generator(spline, retry_target, retry_points));
        expect_published(retry_target, retry_points);
    }
};

TEST_F(spline_generator_seed_admission_integration_test_t, admits_exactly_the_segment_budget)
{
    auto const points = partition(max_segment_count);
    ASSERT_TRUE(generator(spline, initial_target, points));
    expect_published(initial_target, points);
}

TEST_F(spline_generator_seed_admission_integration_test_t, counts_segments_after_normalization)
{
    auto const points = partition(max_segment_count);
    auto raw_points = points;
    raw_points.insert(raw_points.end(), points.rbegin(), points.rend());

    ASSERT_TRUE(generator(spline, initial_target, raw_points));
    expect_published(initial_target, points);
}

TEST_F(spline_generator_seed_admission_integration_test_t, one_segment_over_budget_preserves_destination)
{
    expect_rejected(partition(max_segment_count + 1),
        {.reason = spline_construction_error_reason_t::segment_budget_exhausted,
            .left = x_t{0},
            .right = policy_t::domain_end_fixed});
}

TEST_F(spline_generator_seed_admission_integration_test_t, knot_at_domain_end_preserves_destination)
{
    expect_rejected({policy_t::domain_end_fixed, x_t{3}},
        {.reason = spline_construction_error_reason_t::invalid_seed_partition,
            .left = x_t{3},
            .right = policy_t::domain_end_fixed});
}

TEST_F(spline_generator_seed_admission_integration_test_t, negative_knot_preserves_destination)
{
    expect_rejected({x_t{3}, x_t{-1}},
        {.reason = spline_construction_error_reason_t::invalid_seed_partition, .left = x_t{0}, .right = x_t{-1}});
}

TEST_F(spline_generator_seed_admission_integration_test_t, admits_interval_narrower_than_the_optional_minimum)
{
    auto const points = critical_points_t{x_t{1} >> 1, (x_t{1} >> 1) + (x_t{1} >> 20)};
    ASSERT_TRUE(generator(spline, initial_target, points));
    expect_published(initial_target, points);
}

TEST_F(spline_generator_seed_admission_integration_test_t, admits_one_quantum_interval)
{
    auto const points = critical_points_t{x_t{1} >> 1, (x_t{1} >> 1) + x_t::literal(1)};
    ASSERT_TRUE(generator(spline, initial_target, points));
    expect_published(initial_target, points);
}

// These fixed knots round to the same hosted scalar. The seeder must still keep both.
TEST_F(spline_generator_seed_admission_integration_test_t, admits_distinct_knots_with_equal_hosted_scalars)
{
    auto const points = critical_points_t{x_t{4}, x_t{4} + x_t::literal(1)};
    ASSERT_EQ(from_fixed<scalar_t>(points[0]), from_fixed<scalar_t>(points[1]));
    ASSERT_TRUE(generator(spline, initial_target, points));
    expect_published(initial_target, points);
}

TEST_F(spline_generator_seed_admission_integration_test_t, one_quantum_seed_without_safe_encoding_fails_explicitly)
{
    // only the domain end has a slope too large to encode
    struct steep_endpoint_target_t
    {
        scalar_t value;

        auto gain(scalar_t) const noexcept -> scalar_t { return value; }
        auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
        {
            auto const is_endpoint = x.f == scalar_t{policy_t::domain_end};
            return {value * x.f, is_endpoint ? std::ldexp(x.df, 67) : value * x.df};
        }
    };
    auto const left = policy_t::domain_end_fixed - x_t::literal(1);

    auto const result = generator(spline, steep_endpoint_target_t{2}, {left});

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{.reason = spline_construction_error_reason_t::minimum_interval_width,
            .left = left,
            .right = policy_t::domain_end_fixed}));
}

// a constant gain whose transfer derivative may sit a few ulps away from it, as an integrated mean's does
struct flat_gain_case_t
{
    using scalar_t = float_t;

    char const* name;
    scalar_t gain;
    scalar_t transfer_derivative;
};

// Rounding leaves the encoded end slope slightly negative for most of these. The rest check that a slope that rounds
// the other way still builds the same way.
struct spline_generator_flat_end_integration_test_t : spline_generator_reuse_integration_test_t,
                                                      WithParamInterface<flat_gain_case_t>
{
    struct flat_target_t
    {
        scalar_t value;
        scalar_t transfer_derivative;

        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return value; }
        constexpr auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
        {
            return {value * x.f, transfer_derivative * x.df};
        }
    };

    // the gain of a few output units, far below any tolerance
    static constexpr auto rounding_bound = scalar_t{1e-15};

    flat_target_t const target{.value = GetParam().gain, .transfer_derivative = GetParam().transfer_derivative};
    policy_t::spline_generator_t generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    policy_t::spline_generator_t::result_t const result = generator(spline, target, {});
};

TEST_P(spline_generator_flat_end_integration_test_t, builds_one_segment_within_tolerance)
{
    ASSERT_TRUE(result);
    EXPECT_EQ(result->counts.total(), 1);
    EXPECT_EQ(result->counts.meets_requested_tolerance, 1);
    EXPECT_TRUE(validate_encoded_spline(spline));
}

TEST_P(spline_generator_flat_end_integration_test_t, extension_stays_flat)
{
    ASSERT_TRUE(result);
    auto const far = evaluate_spline(spline, max<x_t>());
    EXPECT_NEAR(from_fixed<scalar_t>(far), target.value, rounding_bound);
}

flat_gain_case_t const flat_gain_cases[] = {
    {"exact", 1.0, 1.0},
    {"two_thirds", 2.0 / 3.0, 2.0 / 3.0},
    {"two_thirds_gain_rounds_up", std::nextafter(2.0 / 3.0, 1.0), 2.0 / 3.0},
    {"two_thirds_gain_rounds_down", std::nextafter(2.0 / 3.0, 0.0), 2.0 / 3.0},
    {"offset_plateau", 2.0 / 3.0 - 0.3, 2.0 / 3.0 - 0.3},
    {"offset_plateau_gain_rounds_up", std::nextafter(2.0 / 3.0 - 0.3, 1.0), 2.0 / 3.0 - 0.3},
    {"zero", 0.0, 0.0},
};
INSTANTIATE_TEST_SUITE_P(gains, spline_generator_flat_end_integration_test_t, ValuesIn(flat_gain_cases),
    test_name_generator_t<flat_gain_case_t>{});

struct falling_gain_case_t
{
    char const* name;
    float_t relative_fall;
};

// Gain falls linearly over the domain, so a cubic transfer reproduces it and the encoding itself is never at fault.
struct spline_generator_falling_end_integration_test_t : spline_generator_reuse_integration_test_t,
                                                         WithParamInterface<falling_gain_case_t>
{
    struct falling_target_t
    {
        scalar_t relative_fall;

        static constexpr auto origin_gain = scalar_t{2} / 3;
        constexpr auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
        {
            return origin_gain * x * (scalar_t{1} - relative_fall * (x / scalar_t{policy_t::domain_end}));
        }
        constexpr auto gain(scalar_t x) const noexcept -> scalar_t
        {
            return origin_gain * (scalar_t{1} - relative_fall * (x / scalar_t{policy_t::domain_end}));
        }
    };

    falling_target_t const target{GetParam().relative_fall};
    policy_t::spline_generator_t generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
};

// the error names the seeded interval, so nothing was split
TEST_P(spline_generator_falling_end_integration_test_t, fails_on_whole_domain_without_splitting)
{
    auto const result = generator(spline, target, {});

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{.reason = spline_construction_error_reason_t::final_gain_decreasing,
            .left = x_t{0},
            .right = policy_t::domain_end_fixed}));
}

TEST_P(spline_generator_falling_end_integration_test_t, fails_on_seeded_final_interval_without_splitting)
{
    auto const result = generator(spline, target, initial_points);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{.reason = spline_construction_error_reason_t::final_gain_decreasing,
            .left = initial_points.back(),
            .right = policy_t::domain_end_fixed}));
}

TEST_P(spline_generator_falling_end_integration_test_t, preserves_destination)
{
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    auto const original = spline;

    ASSERT_FALSE(generator(spline, target, {}));
    expect_preserved(original);
}

// the smallest is just past the admitted noise, and the largest is far above every tolerance
falling_gain_case_t const falling_gain_cases[] = {
    {"just_beyond_noise", 1.5e-14},
    {"below_spline_tolerance", 1e-9},
    {"visible", 0.1},
};
INSTANTIATE_TEST_SUITE_P(falls, spline_generator_falling_end_integration_test_t, ValuesIn(falling_gain_cases),
    test_name_generator_t<falling_gain_case_t>{});

struct spline_generator_seeding_exception_integration_test_t : spline_generator_reuse_integration_test_t
{
    using subdomain_t = policy_t::subdomain_t;
    using interval_result_t = policy_t::interval_factory_t::result_t;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{31};

    struct mock_interval_factory_t
    {
        virtual ~mock_interval_factory_t() = default;
        MOCK_METHOD(interval_result_t, call, (target_t const&, subdomain_t const&));
    };
    StrictMock<mock_interval_factory_t> mock_interval_factory;

    // the seeder's interval-creation seam can propagate exceptions without changing numerical leaves
    struct interval_factory_t
    {
        using error_t = spline_generator_seeding_exception_integration_test_t::error_t;
        mock_interval_factory_t* mock;

        auto operator()(target_t const& target, subdomain_t const& subdomain) const -> interval_result_t
        {
            return mock->call(target, subdomain);
        }
    };

    policy_t::interval_factory_t const create_interval{
        .segment_factory = spline_generator_factory_t<policy_t>{}.create_segment_factory(),
        .calc_right_gain_slope = {},
        .validate_segment = {.propagate = {.shifter = {}}},
        .accept_final_endpoint = {},
        .approximant_factory = {},
        .convert_hermite = {},
        .convert_local_coordinate = {},
        .estimate_residual = {},
    };

    using seeder_t = refinement_pool_seeder_t<policy_t::typestates_t::unseeded_t, policy_t::subdomain_factory_t,
        interval_factory_t, policy_t::max_segment_count, policy_t::log2_domain_end>;
    using generator_t = spline_generator_t<scalar_t, x_t, spline_t, policy_t::typestates_t, policy_t::refinement_pool_t,
        seeder_t, policy_t::refiner_t, policy_t::assembler_t>;
    generator_t generator{
        seeder_t{.create_subdomain = {}, .create_interval = {&mock_interval_factory}},
        policy_t::refiner_t{.assess_approximation = policy_t::approximation_assessor_t{policy_t::spline_gain_tolerance},
            .classify_geometry = {},
            .subdivide = {.bisect = {}, .create_interval = create_interval}},
        policy_t::assembler_t{.sort_intervals = {},
            .project_segments = {},
            .prepare_locator_keys = {},
            .validate_segment_locator = {},
            .extend_tangent = {.y_limit = policy_t::y_limit, .extract_float = {}, .validate = {}}},
    };

    auto expect_real_interval(x_t left, x_t right) -> void
    {
        EXPECT_CALL(mock_interval_factory,
            call(_, AllOf(Field(&subdomain_t::left_x, left), Field(&subdomain_t::right_x, right))))
            .WillOnce([this](target_t const& target, subdomain_t const& subdomain) {
                return create_interval(target, subdomain);
            });
    }
};

TEST_F(spline_generator_seeding_exception_integration_test_t, reuses_real_workspace_after_partial_seeding_exception)
{
    InSequence seq;
    expect_real_interval(x_t{0}, initial_points.front());
    expect_real_interval(initial_points.front(), policy_t::domain_end_fixed);
    ASSERT_TRUE(generator(spline, initial_target, initial_points));
    expect_published(initial_target, initial_points);
    auto const original = spline;

    auto const failure_target = target_t{5};
    auto const failure_points = critical_points_t{x_t{7}};
    expect_real_interval(x_t{0}, failure_points.front());
    EXPECT_CALL(mock_interval_factory,
        call(_,
            AllOf(Field(&subdomain_t::left_x, failure_points.front()),
                Field(&subdomain_t::right_x, policy_t::domain_end_fixed))))
        .WillOnce(Throw(failure));

    EXPECT_THAT([&] { static_cast<void>(generator(spline, failure_target, failure_points)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
    expect_preserved(original);

    expect_real_interval(x_t{0}, retry_points.front());
    expect_real_interval(retry_points.front(), retry_points.back());
    expect_real_interval(retry_points.back(), policy_t::domain_end_fixed);
    ASSERT_TRUE(generator(spline, retry_target, retry_points));
    expect_published(retry_target, retry_points);
}

// exercises the production generator with exceptions originating in mathematical dependencies
struct spline_generator_target_exception_integration_test_t : spline_generator_reuse_integration_test_t
{
    using jet_t = jet_t<scalar_t>;

    struct exception_t
    {
        int_t code;
        scalar_t coordinate;
        auto operator==(exception_t const&) const noexcept -> bool = default;
    };

    // A nonzero cubic gain term produces a quartic transfer, so the initial Hermite fit needs refinement.
    // The linear term keeps the gain and the fitted transfer coefficients away from zero.
    // The sensitivity dependency supplies its exact mean and derivative, without exercising quadrature here.
    struct gain_function_t
    {
        scalar_t cubic_coefficient = 0.0;

        template <typename value_t> auto operator()(value_t x) const -> value_t
        {
            auto const u = x / scalar_t{policy_t::domain_end};
            return scalar_t{2} + cubic_coefficient * (scalar_t{2} * u + u * u * u);
        }
    };

    struct curve_t
    {
        gain_function_t gain;
        std::optional<exception_t> scalar_failure;
        std::optional<exception_t> jet_failure;

        auto operator()(scalar_t x) const -> scalar_t
        {
            if (scalar_failure && x == scalar_failure->coordinate) throw *scalar_failure;
            return gain(x);
        }
        auto operator()(jet_t x) const -> jet_t
        {
            if (jet_failure && x.f == jet_failure->coordinate) throw *jet_failure;
            return gain(x);
        }
    };

    struct antiderivative_t
    {
        using scalar_t = crv::float_t;
        gain_function_t gain;
        std::optional<exception_t> mean_failure;
        std::optional<exception_t> derivative_failure;

        auto mean_integrand(scalar_t x) const -> scalar_t
        {
            if (mean_failure && x == mean_failure->coordinate) throw *mean_failure;
            return gain(x);
        }
        auto derivative(scalar_t x) const -> scalar_t
        {
            if (derivative_failure && x == derivative_failure->coordinate) throw *derivative_failure;
            auto const u = x / scalar_t{policy_t::domain_end};
            return scalar_t{2} + scalar_t{4} * gain.cubic_coefficient * (u + u * u * u);
        }
    };

    policy_t::spline_generator_t generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);

    // Runs a successful publication, the failing request, and a different successful publication on the same workspace.
    template <typename target_t>
    auto expect_exception_and_reuse(target_t const& target, critical_points_t const& points, exception_t failure)
        -> void
    {
        ASSERT_TRUE(generator(spline, initial_target, initial_points));
        expect_published(initial_target, initial_points);
        auto const original = spline;

        EXPECT_THAT([&] { static_cast<void>(generator(spline, target, points)); }, Throws<exception_t>(Eq(failure)));
        expect_preserved(original);

        ASSERT_TRUE(generator(spline, retry_target, retry_points));
        expect_published(retry_target, retry_points);
    }
};

TEST_F(spline_generator_target_exception_integration_test_t, gain_origin_transfer_exception_preserves_destination)
{
    auto const failure = exception_t{107, 0.0};
    auto const target = target::gain_curve_target_t{curve_t{.gain = {}, .scalar_failure = failure, .jet_failure = {}}};
    expect_exception_and_reuse(target, {x_t{8}}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, sensitivity_seed_midpoint_exception_preserves_destination)
{
    // The first interval [0, 8] has already been seeded when the second midpoint is evaluated.
    auto const failure = exception_t{109, 132.0};
    auto const target = target::sensitivity_curve_target_t{
        antiderivative_t{.gain = {}, .mean_failure = {}, .derivative_failure = failure}};
    expect_exception_and_reuse(target, {x_t{8}}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, gain_seed_residual_exception_preserves_destination)
{
    // Select an interior node of the second interval, after the first interval has been seeded.
    auto const left = x_t{8};
    auto const width = policy_t::domain_end_fixed - left;
    auto const node = left + to_fixed<x_t>(policy_t::node_generator_t{}().front() * from_fixed<scalar_t>(width));
    auto const interior_failure = exception_t{113, from_fixed<scalar_t>(node)};
    auto const interior_target
        = target::gain_curve_target_t{curve_t{.gain = {}, .scalar_failure = interior_failure, .jet_failure = {}}};
    expect_exception_and_reuse(interior_target, {left}, interior_failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, sensitivity_seed_residual_exception_preserves_destination)
{
    auto const left = x_t{8};
    auto const width = policy_t::domain_end_fixed - left;
    auto const node = left + to_fixed<x_t>(policy_t::node_generator_t{}().front() * from_fixed<scalar_t>(width));
    auto const failure = exception_t{127, from_fixed<scalar_t>(node)};
    auto const target = target::sensitivity_curve_target_t{
        antiderivative_t{.gain = {}, .mean_failure = failure, .derivative_failure = {}}};
    expect_exception_and_reuse(target, {left}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, gain_child_midpoint_exception_preserves_destination)
{
    // With no interior knots, the initial transfer samples are at 0, 128, and 256.
    // The jet at 64 is only sampled when the production refiner bisects that initial interval.
    auto const failure = exception_t{131, 64.0};
    auto const target = target::gain_curve_target_t{
        curve_t{.gain = {.cubic_coefficient = 0.25}, .scalar_failure = {}, .jet_failure = failure}};
    expect_exception_and_reuse(target, {}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, sensitivity_child_midpoint_exception_preserves_destination)
{
    auto const failure = exception_t{137, 192.0};
    auto const target = target::sensitivity_curve_target_t{
        antiderivative_t{.gain = {.cubic_coefficient = 0.25}, .mean_failure = {}, .derivative_failure = failure}};
    expect_exception_and_reuse(target, {}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, gain_child_residual_exception_preserves_destination)
{
    // The first interior residual node of [0, 128] is distinct from the parent nodes and the transfer knots.
    auto const half = policy_t::domain_end_fixed >> 1;
    auto const node = to_fixed<x_t>(policy_t::node_generator_t{}().front() * from_fixed<scalar_t>(half));
    auto const failure = exception_t{139, from_fixed<scalar_t>(node)};
    auto const target = target::gain_curve_target_t{
        curve_t{.gain = {.cubic_coefficient = 0.25}, .scalar_failure = failure, .jet_failure = {}}};
    expect_exception_and_reuse(target, {}, failure);
}

TEST_F(spline_generator_target_exception_integration_test_t, sensitivity_child_residual_exception_preserves_destination)
{
    auto const half = policy_t::domain_end_fixed >> 1;
    auto const node = to_fixed<x_t>(policy_t::node_generator_t{}().front() * from_fixed<scalar_t>(half));
    auto const failure = exception_t{149, from_fixed<scalar_t>(node)};
    auto const target = target::sensitivity_curve_target_t{
        antiderivative_t{.gain = {.cubic_coefficient = 0.25}, .mean_failure = failure, .derivative_failure = {}}};
    expect_exception_and_reuse(target, {}, failure);
}

// Uses the production quadrature factory and retained target, rather than substituting its mean or derivative.
struct spline_generator_quadrature_exception_integration_test_t : spline_generator_reuse_integration_test_t
{
    struct exception_t
    {
        scalar_t coordinate;
        auto operator==(exception_t const&) const noexcept -> bool = default;
    };

    std::optional<scalar_t> failing_coordinate;

    struct integrand_t
    {
        std::optional<scalar_t> const* failing_coordinate;
        scalar_t value;

        auto operator()(scalar_t x) const -> scalar_t
        {
            if (*failing_coordinate == x) throw exception_t{x};
            return value;
        }
    };

    using factory_t = quadrature::antiderivative_factory_t<scalar_t>;
    target::sensitivity_curve_target_builder_t<factory_t> build_target{
        .build_antiderivative = factory_t{},
        .gain_tolerance = policy_t::target_policy_t::sensitivity_gain_tolerance,
        .depth_limit = policy_t::target_policy_t::sensitivity_depth_limit,
    };
    policy_t::spline_generator_t generator = spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance);
    static constexpr auto knot = scalar_t{8};
    static constexpr auto midpoint = (knot + scalar_t{policy_t::domain_end}) / 2;
    static constexpr auto residual_center = (knot + midpoint) / 2;
    critical_points_t const points{x_t{8}};

    auto expect_exception_and_reuse(scalar_t coordinate) -> void
    {
        ASSERT_TRUE(generator(spline, initial_target, initial_points));
        auto const original = spline;

        auto const result
            = build_target(integrand_t{&failing_coordinate, 5.0}, scalar_t{policy_t::domain_end}, std::array{knot});
        ASSERT_FALSE(result.refinement_limited);
        ASSERT_EQ(result.target.antiderivative.segment_count(), 2);
        failing_coordinate = coordinate;

        EXPECT_THAT([&] { static_cast<void>(generator(spline, result.target, points)); },
            Throws<exception_t>(Eq(exception_t{coordinate})));
        expect_preserved(original);

        failing_coordinate.reset();
        ASSERT_TRUE(generator(spline, result.target, points));
        // Quadrature rounding can require more than one spline segment per critical-point interval.
        // Check the required knot, validity, and analytic gain instead of exact segment count or coefficients.
        EXPECT_TRUE(validate_encoded_spline(spline));
        auto const& locator = spline.segment_locator;
        EXPECT_EQ(locator.x_max(), policy_t::domain_end_fixed);
        EXPECT_EQ(locator.locate(points.front()).origin, points.front());
        expect_gain_matches_target(spline, target_t{5}, policy_t::spline_gain_tolerance);
    }
};

TEST_F(spline_generator_quadrature_exception_integration_test_t, residual_mean_exception_preserves_destination)
{
    // The second interval's midpoint transfer requires the residual mean on [knot, midpoint].
    // Its first quadrature sample is residual_center, beyond all samples of the first interval.
    expect_exception_and_reuse(residual_center);
}

TEST_F(spline_generator_quadrature_exception_integration_test_t, derivative_exception_preserves_destination)
{
    // The residual rule does not sample its right endpoint. The subsequent derivative calls the integrand there.
    expect_exception_and_reuse(midpoint);
}

struct required_quantization_refinement_test_t : Test
{
    using policy_t = base_policy_t;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using scalar_t = policy_t::scalar_t;
    using jet_t = jet_t<scalar_t>;
    using interval_t = policy_t::interval_t;
    using error_t = spline_construction_error_t<x_t>;
    using reason_t = spline_construction_error_reason_t;
    using subdomain_t = policy_t::subdomain_t;

    static constexpr auto quantum = x_t::literal(1);
    static constexpr auto origin = quantum;
    static constexpr auto split = origin + quantum;
    static constexpr auto end = split + quantum;
    static inline auto const delta = from_fixed<scalar_t>(quantum);
    static constexpr auto baseline = scalar_t{1000};
    static constexpr auto increment = scalar_t{-3000};

    // T(x) = baseline*x on the left, plus a cubic increment on the right.
    // The single parent Hermite fit has induced gain 1000, 1375 and 0 at its three coordinates. 1375 is outside y_t,
    // whose limit is just below 1024, so the parent's encoded gain truly overshoots: the range proof fails and the
    // search stops without a candidate. This is not the former limit on the transfer secant, which is 1750 at the
    // middle coordinate and -500 at the right end. Each one-quantum child is exact at its endpoints: the left child is
    // the linear gain 1000, and the right child falls from 1000 to 0.
    struct target_t
    {
        constexpr auto transfer(jet_t x) const noexcept -> jet_t
        {
            if (x.f <= from_fixed<scalar_t>(split)) return baseline * x;
            auto const z = (x - from_fixed<scalar_t>(split)) / delta;
            return baseline * x + increment * delta * z * z * z;
        }

        constexpr auto gain(scalar_t x) const noexcept -> scalar_t
        {
            if (x == scalar_t{0}) return baseline;
            return transfer(jet_t{x, scalar_t{1}}).f / x;
        }
    };

    static constexpr auto factory = spline_generator_factory_t<policy_t>{}.create_segment_factory();
    static constexpr auto create_interval = policy_t::interval_factory_t{
        .segment_factory = factory,
        .calc_right_gain_slope = {},
        .validate_segment = {.propagate = {.shifter = {}}},
        .accept_final_endpoint = {},
        .approximant_factory = {},
        .convert_hermite = {},
        .convert_local_coordinate = {},
        .estimate_residual = {},
    };
    static constexpr auto create_subdomain = policy_t::subdomain_factory_t{};
    static constexpr auto refine = policy_t::refiner_t{
        .assess_approximation = policy_t::approximation_assessor_t{policy_t::spline_gain_tolerance},
        .classify_geometry = {},
        .subdivide = {.bisect = {}, .create_interval = create_interval},
    };

    policy_t::workspace_t workspace;

    // returns the parent's Hermite fit in local coordinates, with u in transfer units
    auto parent_cubic() const -> policy_t::cubic_t
    {
        return policy_t::cubic_t{std::ldexp(scalar_t{-1500}, 2 * x_t::frac_bits),
            std::ldexp(scalar_t{2250}, x_t::frac_bits), baseline, baseline * from_fixed<scalar_t>(origin)};
    }
};

TEST_F(required_quantization_refinement_test_t, expected_parent_gain_overshoots_output_between_its_endpoints)
{
    auto const parent_gain_at_split = parent_cubic()(delta) / from_fixed<scalar_t>(split);
    EXPECT_GT(parent_gain_at_split, from_fixed<scalar_t>(max<y_t>()));
}

TEST_F(required_quantization_refinement_test_t, unproved_range_parent_subdivides_into_two_representable_children)
{
    auto const target = target_t{};
    auto const left_sample = sample_transfer(target, jet_t{from_fixed<scalar_t>(origin), scalar_t{1}});
    auto const subdomain = create_subdomain(target, left_sample, origin, end);

    // Independently establish that the search admits no encoding for the expected parent polynomial.
    auto const parent_segment = factory(parent_cubic(), baseline, end - origin, origin);
    ASSERT_FALSE(parent_segment);
    ASSERT_EQ(parent_segment.error().reason, reason_t::segment_not_representable);

    auto const parent = create_interval(target, subdomain);
    ASSERT_TRUE(parent);
    ASSERT_FALSE(parent->approximation);
    workspace.refinement_pool.push(*parent);

    auto const result = refine(policy_t::typestates_t::unrefined_t{workspace}, target);
    ASSERT_TRUE(result);
    ASSERT_EQ(workspace.completed_intervals.size(), 2u);
    EXPECT_TRUE(workspace.refinement_pool.empty());
    for (auto const& child : workspace.completed_intervals)
    {
        ASSERT_TRUE(child.approximation);
        EXPECT_EQ(child.subdomain.width(), quantum);
        EXPECT_TRUE(segment_validator(child.approximation->segment, quantum, child.subdomain.left_x));
        EXPECT_LE(child.approximation->residual.metric_error, policy_t::spline_gain_tolerance);
    }
}

TEST_F(required_quantization_refinement_test_t, genuine_search_exhaustion_at_one_quantum_is_a_refinement_failure)
{
    // A constant gain beyond the final coefficient field's range cannot be encoded even on one quantum.
    struct target_t
    {
        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return std::ldexp(scalar_t{1}, 67); }
        constexpr auto transfer(jet_t x) const noexcept -> jet_t { return gain(x.f) * x; }
    };
    auto const target = target_t{};
    auto const zero = x_t{0};
    auto const left_sample = sample_transfer(target, jet_t{scalar_t{0}, scalar_t{1}});
    auto const parent = create_interval(target, create_subdomain(target, left_sample, zero, quantum));
    ASSERT_TRUE(parent);
    ASSERT_FALSE(parent->approximation);
    workspace.refinement_pool.push(*parent);

    auto const result = refine(policy_t::typestates_t::unrefined_t{workspace}, target);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), (error_t{.reason = reason_t::minimum_interval_width, .left = zero, .right = quantum}));
    EXPECT_TRUE(workspace.completed_intervals.empty());
}

TEST_F(required_quantization_refinement_test_t, unproved_range_at_one_quantum_is_a_refinement_failure)
{
    // The anchor gain 1000 is representable, but the gain one quantum later is 1100, outside y_t. Below 32 coordinates
    // the range proof checks exact runtime values, so this failure is witnessed rather than conservative.
    struct target_t
    {
        constexpr auto transfer(jet_t x) const noexcept -> jet_t
        {
            auto const left = from_fixed<scalar_t>(quantum);
            if (x.f <= left) return baseline * x;
            return baseline * left + scalar_t{1200} * (x - left);
        }

        constexpr auto gain(scalar_t x) const noexcept -> scalar_t { return transfer(jet_t{x, scalar_t{1}}).f / x; }
    };
    auto const target = target_t{};
    auto const right = quantum + quantum;
    auto const left_sample = sample_transfer(target, jet_t{from_fixed<scalar_t>(quantum), scalar_t{1}});
    auto const parent = create_interval(target, create_subdomain(target, left_sample, quantum, right));
    ASSERT_TRUE(parent);
    ASSERT_FALSE(parent->approximation);
    workspace.refinement_pool.push(*parent);

    auto const result = refine(policy_t::typestates_t::unrefined_t{workspace}, target);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), (error_t{.reason = reason_t::minimum_interval_width, .left = quantum, .right = right}));
}

// The anticipated floor leaves mandatory refinement as it is: an interval with no admissible encoding still splits
// below the optional minimum width, and still fails explicitly at one quantum.
struct prospective_floor_required_refinement_test_t : required_quantization_refinement_test_t
{
    using prospective_policy_t = prospective_floor_policy_t;

    static constexpr auto refine_under_prospective_floor = prospective_policy_t::refiner_t{
        .assess_approximation = prospective_policy_t::approximation_assessor_t{policy_t::spline_gain_tolerance},
        .classify_geometry = {},
        .subdivide = refine.subdivide,
    };
    static_assert(end - origin < prospective_policy_t::subdivision_geometry_classifier_t::min_width);

    // queues the parent from above, whose polynomial has no admissible encoding
    auto queue_parent_without_encoding() -> void
    {
        auto const target = target_t{};
        auto const left_sample = sample_transfer(target, jet_t{from_fixed<scalar_t>(origin), scalar_t{1}});
        auto const parent = create_interval(target, create_subdomain(target, left_sample, origin, end));
        ASSERT_TRUE(parent);
        ASSERT_FALSE(parent->approximation);
        workspace.refinement_pool.push(*parent);
    }

    auto completed_widths() const -> std::vector<x_t>
    {
        auto result = std::vector<x_t>{};
        for (auto const& interval : workspace.completed_intervals) result.push_back(interval.subdomain.width());
        return result;
    }
};

TEST_F(prospective_floor_required_refinement_test_t, splits_below_optional_minimum_into_one_quantum_children)
{
    ASSERT_NO_FATAL_FAILURE(queue_parent_without_encoding());

    ASSERT_TRUE(refine_under_prospective_floor(policy_t::typestates_t::unrefined_t{workspace}, target_t{}));
    EXPECT_EQ(completed_widths(), (std::vector<x_t>{quantum, quantum}));
}

TEST_F(prospective_floor_required_refinement_test_t, genuine_search_exhaustion_at_one_quantum_is_a_refinement_failure)
{
    struct target_t
    {
        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return std::ldexp(scalar_t{1}, 67); }
        constexpr auto transfer(jet_t x) const noexcept -> jet_t { return gain(x.f) * x; }
    };
    auto const target = target_t{};
    auto const zero = x_t{0};
    auto const left_sample = sample_transfer(target, jet_t{scalar_t{0}, scalar_t{1}});
    auto const parent = create_interval(target, create_subdomain(target, left_sample, zero, quantum));
    ASSERT_TRUE(parent);
    ASSERT_FALSE(parent->approximation);
    workspace.refinement_pool.push(*parent);

    auto const result = refine_under_prospective_floor(policy_t::typestates_t::unrefined_t{workspace}, target);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), (error_t{.reason = reason_t::minimum_interval_width, .left = zero, .right = quantum}));
}

// Compares optional refinement under the production and anticipated floors.
//
// The gain has one kink, away from any knot and from every midpoint either floor allows, so each interval containing it
// stays above tolerance however far it is split. Each side of the kink has linear gain and quadratic transfer, which a
// cubic reproduces, so only the intervals containing the kink are refined. The transfer slope G + xG' also stays below
// the gain limit. The runtime format no longer requires that, but it keeps this control unaffected by the format.
struct spline_optional_floor_integration_test_t : Test
{
    using x_t = base_policy_t::x_t;
    using spline_t = base_policy_t::spline_t;
    using critical_points_t = base_policy_t::spline_generator_t::critical_points_t;
    using prospective_policy_t = prospective_floor_policy_t;

    static constexpr auto kink = scalar_t{1.1};
    static constexpr auto slope = scalar_t{1.5};
    static constexpr auto domain_end = scalar_t{base_policy_t::domain_end};
    static_assert(1 + slope * (domain_end - kink) + slope * domain_end < base_policy_t::y_limit);

    // Small enough that the kink misses it at either floor, so that only the floor can stop refinement. The production
    // tolerance does not guarantee that.
    static inline auto const tolerance
        = slope * from_fixed<scalar_t>(prospective_policy_t::subdivision_geometry_classifier_t::min_width) / 16;

    struct target_t
    {
        auto gain(scalar_t x) const noexcept -> scalar_t { return 1 + slope * std::abs(x - kink); }

        auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
        {
            auto const g = gain(x.f);
            auto const dg = x.f < kink ? -slope : slope;
            return {x.f * g, (g + x.f * dg) * x.df};
        }
    };

    spline_t spline;

    template <typename policy_t> auto build(critical_points_t points) -> bool
    {
        auto generator = spline_generator_factory_t<policy_t>{}(tolerance);
        return generator(spline, target_t{}, std::move(points)).has_value();
    }

    auto narrowest_width() const -> x_t
    {
        auto const& locator = spline.segment_locator;
        auto result = locator.x_max();
        for (auto i = int_t{0}; i < locator.segment_count(); ++i)
        {
            result = std::min(result, locator.segment_end(i) - locator.segment_origin(i));
        }
        return result;
    }

    auto has_segment(x_t origin, x_t end) const -> bool
    {
        auto const& locator = spline.segment_locator;
        for (auto i = int_t{0}; i < locator.segment_count(); ++i)
        {
            if (locator.segment_origin(i) == origin && locator.segment_end(i) == end) return true;
        }
        return false;
    }
};

TEST_F(spline_optional_floor_integration_test_t, production_floor_stops_at_its_minimum_width)
{
    ASSERT_TRUE(build<base_policy_t>({}));
    EXPECT_EQ(narrowest_width(), base_policy_t::subdivision_geometry_classifier_t::min_width);
}

TEST_F(spline_optional_floor_integration_test_t, prospective_floor_refines_to_its_minimum_width)
{
    ASSERT_TRUE(build<prospective_policy_t>({}));
    EXPECT_EQ(narrowest_width(), prospective_policy_t::subdivision_geometry_classifier_t::min_width);
}

TEST_F(spline_optional_floor_integration_test_t, prospective_floor_publishes_valid_spline)
{
    ASSERT_TRUE(build<prospective_policy_t>({}));
    EXPECT_TRUE(validate_encoded_spline(spline));
}

// A seed narrower than two minimum widths contains the kink. It is valid geometry, so it is published whole, above
// tolerance, rather than split into children that optional refinement may not create.
struct spline_optional_floor_narrow_seed_test_t : spline_optional_floor_integration_test_t
{
    static constexpr auto half_width = 3 * (prospective_policy_t::subdivision_geometry_classifier_t::min_width >> 2);

    static auto left() -> x_t { return to_fixed<x_t>(kink) - half_width; }
    static auto right() -> x_t { return to_fixed<x_t>(kink) + half_width; }

    auto SetUp() -> void override { ASSERT_TRUE(build<prospective_policy_t>({left(), right()})); }
};

TEST_F(spline_optional_floor_narrow_seed_test_t, is_published_without_children)
{
    EXPECT_TRUE(has_segment(left(), right()));
}

// shows that the seed needed refinement it could not receive
TEST_F(spline_optional_floor_narrow_seed_test_t, is_published_above_tolerance)
{
    auto const x = to_fixed<x_t>(kink);
    auto const error
        = std::abs(from_fixed<scalar_t>(evaluate_spline(spline, x)) - target_t{}.gain(from_fixed<scalar_t>(x)));
    EXPECT_GT(error, tolerance);
}

struct near_origin_power_case_t
{
    char const* name;
    scalar_t alpha;
};

// Fits small powers of x with the production policy.
//
// These gains keep changing in every octave down to the origin, where their slope is infinite. The interval touching
// the origin interpolates T'(0) = G(0) = 0, which is exact at 0 but far from the gain one quantum later. Refinement
// must therefore continue well below 2^-16, and for the smallest powers to the grid itself. Both interpretations are
// compared with their closed forms, so the sensitivity's quadrature is measured too.
struct spline_near_origin_power_integration_test_t : TestWithParam<near_origin_power_case_t>
{
    using policy_t = base_policy_t;
    using x_t = policy_t::x_t;
    using spline_t = policy_t::spline_t;
    using generator_t = policy_t::spline_generator_t;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;

    // Production splines can slightly exceed the gain tolerance off the estimator.
    static constexpr auto error_bound = scalar_t{1.25} * policy_t::spline_gain_tolerance;

    scalar_t const alpha = GetParam().alpha;
    spline_t spline;

    auto build(auto const& target) -> generator_t::result_t
    {
        return spline_generator_factory_t<policy_t>{}(policy_t::spline_gain_tolerance)(spline, target, {});
    }

    auto build_gain() -> generator_t::result_t
    {
        return build(target::gain_curve_target_t{fractional_power_t{.alpha = alpha}});
    }

    auto build_sensitivity() -> generator_t::result_t
    {
        auto const built = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>{
            .build_antiderivative = antiderivative_factory_t{},
            .gain_tolerance = policy_t::target_policy_t::sensitivity_gain_tolerance,
            .first_query = policy_t::target_policy_t::sensitivity_first_query,
            .depth_limit = policy_t::target_policy_t::sensitivity_depth_limit,
        }(fractional_power_t{.alpha = alpha}, scalar_t{policy_t::domain_end});
        EXPECT_FALSE(built.refinement_limited);
        return build(built.target);
    }

    static auto expect_every_segment_within_tolerance(generator_t::result_t const& report) -> void
    {
        ASSERT_TRUE(report);
        EXPECT_EQ(report->counts, (interval_outcome_counts_t{.meets_requested_tolerance = report->counts.total()}));
    }

    // measures k/8 of each segment for k = 0..7, which includes coordinates that the residual estimator never samples
    auto max_error(scalar_t expected_gain_at_one) const -> scalar_t
    {
        auto const& locator = spline.segment_locator;
        auto result = scalar_t{0};
        for (auto segment = int_t{0}; segment < locator.segment_count(); ++segment)
        {
            auto const origin = locator.segment_origin(segment);
            auto const width = (locator.segment_end(segment) - origin).value;
            for (auto eighth = int64_t{0}; eighth < 8; ++eighth)
            {
                auto const x = origin + x_t::literal(width * eighth / 8);
                auto const expected = expected_gain_at_one * std::pow(from_fixed<scalar_t>(x), alpha);
                result = std::max(result, std::abs(from_fixed<scalar_t>(evaluate_spline(spline, x)) - expected));
            }
        }
        return result;
    }
};

TEST_P(spline_near_origin_power_integration_test_t, gain_segments_meet_tolerance)
{
    expect_every_segment_within_tolerance(build_gain());
}

TEST_P(spline_near_origin_power_integration_test_t, sensitivity_segments_meet_tolerance)
{
    expect_every_segment_within_tolerance(build_sensitivity());
}

TEST_P(spline_near_origin_power_integration_test_t, gain_matches_closed_form)
{
    ASSERT_TRUE(build_gain());
    EXPECT_LE(max_error(1), error_bound);
}

TEST_P(spline_near_origin_power_integration_test_t, sensitivity_matches_closed_form)
{
    ASSERT_TRUE(build_sensitivity());
    EXPECT_LE(max_error(1 / (1 + alpha)), error_bound);
}

TEST_P(spline_near_origin_power_integration_test_t, gain_at_origin_is_zero)
{
    ASSERT_TRUE(build_gain());
    EXPECT_EQ(evaluate_spline(spline, x_t{0}), y_t{0});
}

TEST_P(spline_near_origin_power_integration_test_t, sensitivity_at_origin_is_zero)
{
    ASSERT_TRUE(build_sensitivity());
    EXPECT_EQ(evaluate_spline(spline, x_t{0}), y_t{0});
}

near_origin_power_case_t const near_origin_power_cases[] = {
    {"one_half", 0.5},
    {"one_tenth", 0.1},
    {"one_hundredth", 0.01},
};
INSTANTIATE_TEST_SUITE_P(powers, spline_near_origin_power_integration_test_t, ValuesIn(near_origin_power_cases),
    test_name_generator_t<near_origin_power_case_t>{});

// Checks the report returned by the production generator.
//
// The expected errors come from measuring the published segments again with the production estimator. An interval that
// was replaced, repeated, or left out of the report would make the two disagree.
struct spline_refinement_report_integration_test_t : Test
{
    using policy_t = base_policy_t;
    using x_t = policy_t::x_t;
    using spline_t = policy_t::spline_t;
    using jet_t = jet_t<scalar_t>;
    using report_t = policy_t::refinement_report_t;
    using critical_points_t = policy_t::spline_generator_t::critical_points_t;
    using generator_t = policy_t::spline_generator_t;

    static constexpr auto min_width = policy_t::subdivision_geometry_classifier_t::min_width;

    spline_generator_factory_t<policy_t> create_generator;
    spline_t spline;

    // measures the published segments from left to right, and keeps the first of equal errors
    auto expect_report_describes_spline(
        generator_t::result_t const& report, auto const& target, scalar_t tolerance) const -> void
    {
        auto const assess = policy_t::approximation_assessor_t{tolerance};
        auto max_error = std::optional<report_t::interval_error_t>{};
        auto excess = std::optional<report_t::tolerance_excess_t>{};
        auto const& locator = spline.segment_locator;
        for (auto i = int_t{0}; i < locator.segment_count(); ++i)
        {
            auto const left = locator.segment_origin(i);
            auto const right = locator.segment_end(i);
            auto const residual = policy_t::residual_estimator_t{}(
                target, policy_t::approximant_t{spline.segments[i], left}, left, left + ((right - left) >> 1), right);
            auto const assessment = assess(residual);
            auto const error = report_t::interval_error_t{.left = left,
                .right = right,
                .metric_error = residual.metric_error,
                .effective_tolerance = assessment.effective_tolerance};

            if (!max_error || error.metric_error > max_error->metric_error) max_error = error;
            if (assessment.quality != approximation_quality_t::exceeds_effective_tolerance) continue;
            if (!excess) excess = report_t::tolerance_excess_t{.worst = error, .left = left, .right = right};
            if (error.metric_error > excess->worst.metric_error) excess->worst = error;
            excess->right = right;
        }

        ASSERT_TRUE(report);
        EXPECT_EQ(report->requested_tolerance, tolerance);
        EXPECT_EQ(report->counts.total(), locator.segment_count());
        EXPECT_EQ(report->max_error, max_error);
        EXPECT_EQ(report->excess, excess);
    }

    // a cubic gain, so the transfer is quartic and no cubic segment reproduces it
    struct curved_target_t
    {
        constexpr auto gain(scalar_t x) const noexcept -> scalar_t
        {
            auto const u = x / scalar_t{policy_t::domain_end};
            return 2 + u * u * u;
        }

        constexpr auto transfer(jet_t x) const noexcept -> jet_t
        {
            auto const u = x.f / scalar_t{policy_t::domain_end};
            return {x.f * gain(x.f), (2 + 4 * u * u * u) * x.df};
        }
    };

    struct constant_target_t
    {
        scalar_t value;

        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return value; }
        constexpr auto transfer(jet_t x) const noexcept -> jet_t { return value * x; }
    };

    // a constant gain with one sample out of place, which no subdivision can fit
    struct displaced_sample_target_t
    {
        scalar_t coordinate;

        constexpr auto gain(scalar_t x) const noexcept -> scalar_t { return x == coordinate ? 2.001 : 2.0; }
        constexpr auto transfer(jet_t x) const noexcept -> jet_t { return scalar_t{2} * x; }
    };
};

TEST_F(spline_refinement_report_integration_test_t, curve_within_tolerance_has_no_excess)
{
    auto const target = curved_target_t{};
    auto const report = create_generator(policy_t::spline_gain_tolerance)(spline, target, {});

    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, policy_t::spline_gain_tolerance));
    EXPECT_EQ(report->counts,
        (interval_outcome_counts_t{.meets_requested_tolerance = spline.segment_locator.segment_count()}));
}

// The displaced sample is at the knot that a one-quantum interval shares with its left neighbor. The neighbor is
// refined down to the minimum width, and the one-quantum interval has no midpoint.
TEST_F(spline_refinement_report_integration_test_t, geometric_limits_name_their_intervals)
{
    auto const knot = x_t{1} >> 1;
    auto const next = knot + x_t::literal(1);
    auto const target = displaced_sample_target_t{from_fixed<scalar_t>(knot)};
    auto const report = create_generator(policy_t::spline_gain_tolerance)(spline, target, {knot, next});

    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, policy_t::spline_gain_tolerance));
    EXPECT_EQ(report->counts.no_interior_midpoint, 1);
    EXPECT_EQ(report->counts.children_below_min_width, 1);
    EXPECT_EQ(report->counts.segment_budget_exhausted, 0);
    ASSERT_TRUE(report->excess);
    EXPECT_EQ(report->excess->left, knot - min_width);
    EXPECT_EQ(report->excess->right, next);
}

// This tolerance needs more segments than the budget allows, so only the budget ends optional refinement.
TEST_F(spline_refinement_report_integration_test_t, exhausted_budget_is_counted_for_unfinished_intervals)
{
    static constexpr auto tolerance = scalar_t{1e-12};
    auto const target = curved_target_t{};
    auto const report = create_generator(tolerance)(spline, target, {});

    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, tolerance));
    EXPECT_EQ(report->counts.total(), policy_t::max_segment_count);
    EXPECT_GT(report->counts.segment_budget_exhausted, 0);
}

// a full budget does not imply that any interval falls short
TEST_F(spline_refinement_report_integration_test_t, full_budget_of_accepted_intervals_has_no_excess)
{
    auto points = critical_points_t{};
    for (auto i = int_t{1}; i < policy_t::max_segment_count; ++i) points.push_back(x_t{i} >> 1);
    auto const target = constant_target_t{2};
    auto const report = create_generator(policy_t::spline_gain_tolerance)(spline, target, points);

    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, policy_t::spline_gain_tolerance));
    EXPECT_EQ(report->counts, (interval_outcome_counts_t{.meets_requested_tolerance = policy_t::max_segment_count}));
}

// No production tolerance is this strict, so a zero tolerance leaves only the rounding-noise allowance. The gain falls
// between fixed values, so its error is not zero.
TEST_F(spline_refinement_report_integration_test_t, error_within_rounding_noise_has_no_excess)
{
    static constexpr auto tolerance = scalar_t{0};
    auto const target = constant_target_t{0.1};
    auto const report = create_generator(tolerance)(spline, target, {});

    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, tolerance));
    EXPECT_EQ(report->counts, (interval_outcome_counts_t{.meets_effective_tolerance = 1}));
}

// The first request exhausts the budget and the second fails, leaving a partial workspace. Neither may appear in the
// report of the third.
TEST_F(spline_refinement_report_integration_test_t, reused_generator_reports_only_the_latest_request)
{
    static constexpr auto tolerance = scalar_t{1e-12};
    auto generator = create_generator(tolerance);
    auto const exhausted = generator(spline, curved_target_t{}, {});
    ASSERT_TRUE(exhausted && exhausted->excess);
    ASSERT_FALSE(generator(spline, constant_target_t{2048}, {x_t{1}}));

    auto const target = constant_target_t{3};
    auto const report = generator(spline, target, {x_t{11}, x_t{19}});
    ASSERT_NO_FATAL_FAILURE(expect_report_describes_spline(report, target, tolerance));
    EXPECT_EQ(report->counts, (interval_outcome_counts_t{.meets_requested_tolerance = 3}));
}

// A linear gain with slope 3.5 keeps G below 900, but its transfer slope G + xG' passes the gain format's limit of
// 1024 near x = 147. Before the runtime evaluated gain by delayed alignment, it aligned that transfer secant to the
// gain format and saturated it, so refinement exhausted the segment budget with gain errors above 1. Now only the
// intervals containing the kink stay above tolerance, limited by the production width floor as in the slope-1.5 control
// above.
struct spline_steep_linear_gain_integration_test_t : Test
{
    using x_t = base_policy_t::x_t;
    using y_t = base_policy_t::y_t;
    using spline_t = base_policy_t::spline_t;

    static constexpr auto kink = scalar_t{1.1};
    static constexpr auto slope = scalar_t{3.5};
    static constexpr auto domain_end = scalar_t{base_policy_t::domain_end};
    static_assert(1 + slope * (domain_end - kink) < base_policy_t::y_limit);

    // leaves room for ordinary production splines, which can slightly exceed the gain tolerance off the estimator; the
    // saturated spline measured 1.2
    static constexpr auto ordinary_bound = 5 * base_policy_t::spline_gain_tolerance;

    struct target_t
    {
        auto gain(scalar_t x) const noexcept -> scalar_t { return 1 + slope * std::abs(x - kink); }

        auto transfer(jet_t<scalar_t> x) const noexcept -> jet_t<scalar_t>
        {
            auto const g = gain(x.f);
            auto const dg = x.f < kink ? -slope : slope;
            return {x.f * g, (g + x.f * dg) * x.df};
        }
    };

    spline_t spline;

    auto SetUp() -> void override
    {
        auto generator = spline_generator_factory_t<base_policy_t>{}(base_policy_t::spline_gain_tolerance);
        ASSERT_TRUE(generator(spline, target_t{}, {}));
    }

    auto contains_kink(int_t segment) const -> bool
    {
        auto const kink_fixed = to_fixed<x_t>(kink);
        auto const& locator = spline.segment_locator;
        return locator.segment_origin(segment) <= kink_fixed && kink_fixed <= locator.segment_end(segment);
    }

    // measures k/8 of each segment for k = 1..7, which the residual estimator never samples
    auto max_error_away_from_kink() const -> scalar_t
    {
        auto const& locator = spline.segment_locator;
        auto result = scalar_t{0};
        for (auto segment = int_t{0}; segment < locator.segment_count(); ++segment)
        {
            if (contains_kink(segment)) continue;
            auto const origin = locator.segment_origin(segment);
            auto const width = (locator.segment_end(segment) - origin).value;
            for (auto eighth = int64_t{1}; eighth < 8; ++eighth)
            {
                auto const x = origin + x_t::literal(width / 8 * eighth);
                auto const error = std::abs(
                    from_fixed<scalar_t>(evaluate_spline(spline, x)) - target_t{}.gain(from_fixed<scalar_t>(x)));
                result = std::max(result, error);
            }
        }
        return result;
    }
};

// a target that stays inside the format would not reproduce the saturation
TEST_F(spline_steep_linear_gain_integration_test_t, transfer_slope_exceeds_gain_format)
{
    EXPECT_GT(1 + slope * (domain_end - kink) + slope * domain_end, from_fixed<scalar_t>(max<y_t>()));
}

TEST_F(spline_steep_linear_gain_integration_test_t, builds_within_segment_budget)
{
    EXPECT_LT(spline.segment_locator.segment_count(), base_policy_t::max_segment_count);
}

TEST_F(spline_steep_linear_gain_integration_test_t, refines_kink_only_to_production_width_floor)
{
    auto const& locator = spline.segment_locator;
    auto narrowest_kink_width = locator.x_max();
    for (auto segment = int_t{0}; segment < locator.segment_count(); ++segment)
    {
        if (!contains_kink(segment)) continue;
        narrowest_kink_width
            = std::min(narrowest_kink_width, locator.segment_end(segment) - locator.segment_origin(segment));
    }
    EXPECT_EQ(narrowest_kink_width, base_policy_t::subdivision_geometry_classifier_t::min_width);
}

TEST_F(spline_steep_linear_gain_integration_test_t, meets_bound_away_from_kink)
{
    EXPECT_LE(max_error_away_from_kink(), ordinary_bound);
}

} // namespace
} // namespace crv::spline
