// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "rules.hpp"
#include "rules_resolution_test.hpp"
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <algorithm>
#include <cmath>
#include <format>
#include <gmock/gmock.h>
#include <limits>
#include <numbers>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

namespace crv::quadrature::rules {
namespace {

using scalar_t = float_t;

// ====================================================================================================================
// compile-time tests
// ====================================================================================================================

constexpr auto near(scalar_t a, scalar_t b, scalar_t tolerance = 1e-12) noexcept -> bool
{
    return abs(a - b) <= tolerance;
}

constexpr auto power(scalar_t base, int exponent) noexcept -> scalar_t
{
    auto result = scalar_t{1};
    for (auto i = 0; i < exponent; ++i) { result *= base; }
    return result;
}

constexpr auto rule = gauss_kronrod_t<scalar_t>{};

// constant: f(x) = 5, integral [0, 2] = 10
static_assert(near(rule.integrate(0.0, 2.0, [](scalar_t) { return 5.0; }), 10.0));

// direct interval means
static_assert(near(rule.average(0.0, 2.0, [](scalar_t) { return 5.0; }), 5.0));
static_assert(near(rule.average(2.0, 6.0, [](scalar_t x) { return x; }), 4.0));
static_assert(near(rule.average(3.0, 7.0, [](scalar_t x) { return x * x; }), 79.0 / 3.0));

constexpr auto tiny_left = scalar_t{1};
constexpr auto tiny_right = tiny_left + scalar_t{0x1p-30};
constexpr auto tiny_midpoint = std::midpoint(tiny_left, tiny_right);
constexpr auto tiny_affine = [](scalar_t x) { return 2.0 * x + 3.0; };
constexpr auto tiny_average = rule.average(tiny_left, tiny_right, tiny_affine);
static_assert(near(tiny_average, 2.0 * tiny_midpoint + 3.0));
static_assert(near(tiny_average, rule.integrate(tiny_left, tiny_right, tiny_affine) / (tiny_right - tiny_left)));

// reversed bounds: f(x) = x^2, integral [2, 0] = -8/3
static_assert(near(rule.integrate(2.0, 0.0, [](scalar_t x) { return x * x; }), -8.0 / 3.0));

// zero-width: f(x) = x^2, integral [1, 1] = 0, mean is f(1)
static_assert(rule.integrate(1.0, 1.0, [](scalar_t x) { return x * x; }) == 0.0);
static_assert(rule.integrate(-0.0, 0.0, [](scalar_t) { return 5.0; }) == 0.0);
static_assert(
    rule.estimate(1.0, 1.0, [](scalar_t x) { return x * x; }) == gauss_kronrod_t<scalar_t>::estimate_t{0.0, 0.0});
static_assert(rule.average(3.0, 3.0, [](scalar_t x) { return x * x; }) == 9.0);

// negative bounds: f(x) = x^2, integral [-3, -1] = 26/3
static_assert(near(rule.integrate(-3.0, -1.0, [](scalar_t x) { return x * x; }), 26.0 / 3.0));

// large offset: f(x) = x^2, integral [1000, 1002] = 6012008/3
static_assert(near(rule.integrate(1000.0, 1002.0, [](scalar_t x) { return x * x; }), 6012008.0 / 3.0, 1e-6));

// tiny interval: f(x) = x^2, integral [0, 0.001] = 1e-9/3
static_assert(near(rule.integrate(0.0, 0.001, [](scalar_t x) { return x * x; }), 1e-9 / 3.0));

// odd function, symmetric bounds: f(x) = x^3, integral [-1, 1] = 0
static_assert(near(rule.integrate(-1.0, 1.0, [](scalar_t x) { return power(x, 3); }), 0.0));

// odd function, asymmetric bounds: f(x) = x^3, integral [1, 3] = 20
static_assert(near(rule.integrate(1.0, 3.0, [](scalar_t x) { return power(x, 3); }), 20.0));

// rational to transcendental, f(x) = 1 / x, integral [1, 2] = ln(2) ≈ 0.6931471805599453
static_assert(near(rule.integrate(1.0, 2.0, [](scalar_t x) { return 1.0 / x; }), 0.6931471805599453, 1e-5));

// rational to transcendental, f(x) = 1 / (1 + x^2), integral [0, 1] = arctan(1) = pi/4 ≈ 0.7853981633974483
static_assert(near(rule.integrate(0.0, 1.0, [](scalar_t x) { return 1.0 / (1.0 + x * x); }), 0.7853981633974483, 1e-5));

// --------------------------------------------------------------------------------------------------------------------
// precision
// --------------------------------------------------------------------------------------------------------------------

// total exact
//
// G7 is exact up to degree 13 (2n - 1). K15 is also exact.
// Integral of x^13 on [0, 1] = 1/14. Both rules agree exactly, so error estimate is ~0.
constexpr auto total_exact = rule.estimate(0.0, 1.0, [](scalar_t x) { return power(x, 13); });
static_assert(near(total_exact.sum, 1.0 / 14.0));
static_assert(near(total_exact.error, 0.0, 1e-14));

// K15 exact
//
// K15 is exact up to degree 23 (3n + 2). G7 fails.
// Integral of x^23 on [0, 1] = 1/24. K15 computes the exact value, but the error estimate is > 0.
constexpr auto k15_exact = rule.estimate(0.0, 1.0, [](scalar_t x) { return power(x, 23); });
static_assert(near(k15_exact.sum, 1.0 / 24.0));
static_assert(k15_exact.error > 1e-8);

// demonstrated failure
//
// K15 exactness mathematically ends at degree 23. For degree 24, the theoretical truncation error falls below the
// resolution of scalar_t. Degree 40 produces a truncation error large enough to detect without arbitrary precision.
constexpr auto demonstrated_failure = rule.estimate(0.0, 1.0, [](scalar_t x) { return power(x, 40); });
static_assert(abs(demonstrated_failure.sum - (1.0 / 41.0)) > std::numeric_limits<scalar_t>::epsilon());
static_assert(demonstrated_failure.error > 1e-8);

// reversed bounds negate the area but not the error
constexpr auto reversed = rule.estimate(1.0, 0.0, [](scalar_t x) { return power(x, 23); });
static_assert(near(reversed.sum, -1.0 / 24.0));
static_assert(near(reversed.error, k15_exact.error, 1e-15));

// a zero area, zero error, and zero mean are valid results
constexpr auto zero_integrand = [](scalar_t) { return 0.0; };
static_assert(rule.estimate(0.0, 1.0, zero_integrand) == gauss_kronrod_t<scalar_t>::estimate_t{0.0, 0.0});
static_assert(rule.integrate(0.0, 1.0, zero_integrand) == 0.0);
static_assert(rule.average(0.0, 1.0, zero_integrand) == 0.0);

// a negative mean is valid
static_assert(near(rule.average(2.0, 6.0, [](scalar_t x) { return -x; }), -4.0));

// ====================================================================================================================
// runtime tests
// ====================================================================================================================

TEST(quadrature_rules_test, direct_average_matches_analytic_smooth_nonlinear_mean_away_from_zero)
{
    auto constexpr left = scalar_t{1.25};
    auto constexpr right = scalar_t{2.75};
    auto const expected = (std::cos(left) - std::cos(right)) / (right - left);
    auto const actual = rule.average(left, right, [](scalar_t x) { return std::sin(x); });

    EXPECT_NEAR(actual, expected, 1e-14);
    EXPECT_NEAR(actual, rule.integrate(left, right, [](scalar_t x) { return std::sin(x); }) / (right - left), 1e-14);
}

// endpoint singularity: f(x) = ln(x), integral [0, 1] = -1
TEST(quadrature_rules_test, endpoint_singularity_log)
{
    auto constexpr expected = -1.0;
    auto const actual = rule.integrate(0.0, 1.0, [](scalar_t x) { return std::log(x); });
    EXPECT_NEAR(actual, expected, 5e-2);
}

// endpoint singularity: f(x) = 1/sqrt(x), integral [0, 1] = 2
TEST(quadrature_rules_test, endpoint_singularity_sqrt)
{
    auto constexpr expected = 2.0;
    auto const actual = rule.integrate(0.0, 1.0, [](scalar_t x) { return 1.0 / std::sqrt(x); });
    EXPECT_NEAR(actual, expected, 5e-2);
}

// fractional power law: f(x) = x^1.5, integral [0, 1] = 0.4
TEST(quadrature_rules_test, fractional_power_law)
{
    auto constexpr expected = 0.4;
    auto const actual = rule.estimate(0.0, 1.0, [](scalar_t x) { return std::pow(x, 1.5); });

    EXPECT_NEAR(actual.sum, expected, 1e-7);
    EXPECT_GT(actual.error, 0.0);
    EXPECT_LT(actual.error, 1e-5);
    EXPECT_LE(crv::abs(expected - actual.sum), actual.error);
}

// smooth transcendental: f(x) = ln(x), integral [1, 2] = 2*ln(2) - 1
TEST(quadrature_rules_test, smooth_transcendental_log)
{
    auto const expected = 2.0 * std::log(2.0) - 1.0;
    auto const actual = rule.estimate(1.0, 2.0, [](scalar_t x) { return std::log(x); });

    EXPECT_NEAR(actual.sum, expected, 1e-14);
    EXPECT_LE(crv::abs(expected - actual.sum), actual.error);
}

// oscillatory: f(x) = sin(10x), integral [0, pi] = 0 (5 full periods, symmetric)
TEST(quadrature_rules_test, oscillatory_sin)
{
    auto constexpr expected = 0.0;
    auto const actual = rule.estimate(0.0, std::numbers::pi, [](scalar_t x) { return std::sin(10.0 * x); });

    EXPECT_NEAR(actual.sum, expected, 1e-14);
    EXPECT_LE(crv::abs(expected - actual.sum), actual.error);
}

using operation_t = rule_operation_t;

struct quadrature_rule_test_t : Test
{
    using scalar_t = float_t;
    using rule_t = gauss_kronrod_t<scalar_t>;
    using estimate_t = rule_t::estimate_t;

    struct mock_integrand_t
    {
        virtual ~mock_integrand_t() = default;
        MOCK_METHOD(scalar_t, call, (scalar_t), (const));
    };
    StrictMock<mock_integrand_t> mock_integrand;

    struct integrand_t
    {
        mock_integrand_t* mock;
        auto operator()(scalar_t x) const -> scalar_t { return mock->call(x); }
    };

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{89};
    rule_t sut;
    integrand_t integrand{&mock_integrand};

    // reduces each operation to its area or mean
    auto evaluate(operation_t operation, scalar_t left, scalar_t right, auto const& integrand) const -> scalar_t
    {
        switch (operation)
        {
            case operation_t::estimate: return sut.estimate(left, right, integrand).sum;
            case operation_t::integrate: return sut.integrate(left, right, integrand);
            case operation_t::average: return sut.average(left, right, integrand);
        }
        std::unreachable();
    }
};

// the strict mock rejects every call that a test does not expect
TEST_F(quadrature_rule_test_t, zero_width_integral_does_not_call_integrand)
{
    EXPECT_EQ(sut.integrate(2.0, 2.0, integrand), 0.0);
}

TEST_F(quadrature_rule_test_t, zero_width_estimate_does_not_call_integrand)
{
    EXPECT_EQ(sut.estimate(2.0, 2.0, integrand), (estimate_t{.sum = 0.0, .error = 0.0}));
}

TEST_F(quadrature_rule_test_t, zero_width_mean_is_one_exact_sample)
{
    EXPECT_CALL(mock_integrand, call(2.0)).WillOnce(Return(0.1));
    EXPECT_EQ(sut.average(2.0, 2.0, integrand), 0.1);
}

TEST_F(quadrature_rule_test_t, zero_width_mean_propagates_integrand_exception)
{
    EXPECT_CALL(mock_integrand, call(2.0)).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { sut.average(2.0, 2.0, integrand); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct sampling_case_t
{
    operation_t operation;
    // -1 requests a complete successful evaluation; 0 is the center, 1 through 7 are symmetric pairs.
    int_t failing_pair;
    bool fail_second = false;
};

struct quadrature_rule_sampling_test_t : quadrature_rule_test_t, WithParamInterface<sampling_case_t>
{
    static constexpr auto left = scalar_t{2};
    static constexpr auto right = scalar_t{6};
    static constexpr auto center = scalar_t{4};
    static constexpr auto sample = scalar_t{3};

    // matches a node to within rounding of its mapping
    static auto at(scalar_t coordinate) { return DoubleNear(coordinate, 4e-15); }

    // Checks each pair's coordinates and sequence without specifying operand evaluation order.
    auto expect_samples(sampling_case_t const& param) -> void
    {
        if (param.failing_pair == 0)
        {
            EXPECT_CALL(mock_integrand, call(center)).WillOnce(Throw(failure));
            return;
        }
        ExpectationSet previous;
        previous += EXPECT_CALL(mock_integrand, call(center)).WillOnce(Return(sample));
        for (auto i = int_t{0}; i < rule_t::k15_symmetric_sample_count; ++i)
        {
            auto const offset = rule_t::abscissas[i] * scalar_t{2};
            if (param.failing_pair == i + 1)
            {
                if (param.fail_second)
                {
                    EXPECT_CALL(mock_integrand, call(AnyOf(at(center + offset), at(center - offset))))
                        .After(previous)
                        .WillOnce(Return(sample))
                        .WillOnce(Throw(failure));
                }
                else
                {
                    EXPECT_CALL(mock_integrand, call(AnyOf(at(center + offset), at(center - offset))))
                        .After(previous)
                        .WillOnce(Throw(failure));
                }
                return;
            }
            ExpectationSet pair;
            pair += EXPECT_CALL(mock_integrand, call(at(center + offset))).After(previous).WillOnce(Return(sample));
            pair += EXPECT_CALL(mock_integrand, call(at(center - offset))).After(previous).WillOnce(Return(sample));
            previous = pair;
        }
    }
};

TEST_P(quadrature_rule_sampling_test_t, samples_and_propagates)
{
    auto const param = GetParam();
    expect_samples(param);
    auto const run = [&] { return evaluate(param.operation, left, right, integrand); };
    if (param.failing_pair >= 0) { EXPECT_THAT(run, Throws<exception_t>(Field(&exception_t::code, failure.code))); }
    else
    {
        auto const expected = param.operation == operation_t::average ? sample : sample * (right - left);
        EXPECT_NEAR(run(), expected, 1e-14);
    }
}

sampling_case_t const sampling_cases[] = {
    {operation_t::estimate, -1},
    {operation_t::estimate, 0},
    {operation_t::estimate, 1},
    {operation_t::estimate, 1, true},
    {operation_t::estimate, 2},
    {operation_t::estimate, 2, true},
    {operation_t::estimate, 7},
    {operation_t::estimate, 7, true},
    {operation_t::integrate, -1},
    {operation_t::integrate, 0},
    {operation_t::integrate, 1},
    {operation_t::integrate, 1, true},
    {operation_t::integrate, 7},
    {operation_t::integrate, 7, true},
    {operation_t::average, -1},
    {operation_t::average, 0},
    {operation_t::average, 1},
    {operation_t::average, 1, true},
    {operation_t::average, 7},
    {operation_t::average, 7, true},
};
INSTANTIATE_TEST_SUITE_P(sampling, quadrature_rule_sampling_test_t, ValuesIn(sampling_cases));

// --------------------------------------------------------------------------------------------------------------------
// invalid results
// --------------------------------------------------------------------------------------------------------------------

constexpr auto max_value = std::numeric_limits<scalar_t>::max();
constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();

constexpr operation_t operations[] = {operation_t::estimate, operation_t::integrate, operation_t::average};

struct nonfinite_sample_case_t
{
    std::string name;
    operation_t operation;
    scalar_t coordinate;
    scalar_t value;
};

// published K15 nodes mapped by hand onto [2, 6], rather than taken from the rule
auto nonfinite_sample_cases() -> std::vector<nonfinite_sample_case_t>
{
    struct node_t
    {
        char const* name;
        scalar_t coordinate;
    };
    struct value_t
    {
        char const* name;
        scalar_t value;
    };
    node_t const nodes[] = {
        {"center", 4.0},
        {"g7_node_right", 4.0 + 2 * 0.741531185599394},
        {"k15_only_node_left", 4.0 - 2 * 0.586087235467691},
        {"outermost_left", 4.0 - 2 * 0.991455371120813},
    };
    value_t const values[] = {{"nan", nan_value}, {"positive_infinity", inf_value}, {"negative_infinity", -inf_value}};

    auto result = std::vector<nonfinite_sample_case_t>{};
    for (auto const operation : operations)
    {
        for (auto const& node : nodes)
        {
            for (auto const& value : values)
            {
                result.push_back({std::format("{}_{}_{}", operation_name(operation), node.name, value.name), operation,
                    node.coordinate, value.value});
            }
        }
    }
    return result;
}

struct quadrature_rule_nonfinite_sample_test_t : quadrature_rule_test_t, WithParamInterface<nonfinite_sample_case_t>
{};

TEST_P(quadrature_rule_nonfinite_sample_test_t, reports_operation_and_interval)
{
    auto const& param = GetParam();
    auto hits = int_t{0};
    auto const defective = [&](scalar_t x) {
        if (!near(x, param.coordinate)) return scalar_t{3};
        ++hits;
        return param.value;
    };

    EXPECT_THAT([&] { static_cast<void>(evaluate(param.operation, 2.0, 6.0, defective)); },
        throws_diagnostic<rule_error_t<scalar_t>>(rule_error_t<scalar_t>{
            .reason = rule_error_reason_t::result_not_finite,
            .operation = param.operation,
            .left = 2.0,
            .right = 6.0,
        }));
    EXPECT_EQ(hits, 1);
}

INSTANTIATE_TEST_SUITE_P(samples, quadrature_rule_nonfinite_sample_test_t, ValuesIn(nonfinite_sample_cases()),
    test_name_generator_t<nonfinite_sample_case_t>{});

struct quadrature_rule_invalid_result_test_t : quadrature_rule_test_t, WithParamInterface<operation_t>
{
    using error_t = rule_error_t<scalar_t>;

    auto expect_nonfinite_result(scalar_t left, scalar_t right, auto const& integrand) const -> void
    {
        EXPECT_THAT([&] { static_cast<void>(evaluate(GetParam(), left, right, integrand)); },
            throws_diagnostic<error_t>(error_t{
                .reason = rule_error_reason_t::result_not_finite,
                .operation = GetParam(),
                .left = left,
                .right = right,
            }));
    }
};

// opposite infinities in one pair add up to NaN
TEST_P(quadrature_rule_invalid_result_test_t, rejects_opposite_infinities)
{
    expect_nonfinite_result(2.0, 6.0, [](scalar_t x) {
        return x < 2.5 ? -inf_value : x > 5.5 ? inf_value : scalar_t{0};
    });
}

// the exact area is max / 2 and the exact mean is max, but each unweighted pair overflows
TEST_P(quadrature_rule_invalid_result_test_t, rejects_pair_overflow_despite_representable_answer)
{
    expect_nonfinite_result(0.0, 0.5, [](scalar_t) { return max_value; });
}

// every pair sums to max exactly, so only the accumulated sum overflows
TEST_P(quadrature_rule_invalid_result_test_t, rejects_accumulated_overflow)
{
    expect_nonfinite_result(0.0, 0.5, [](scalar_t x) { return x == 0.25 ? max_value : max_value / 2; });
}

TEST_P(quadrature_rule_invalid_result_test_t, reports_reversed_bounds_as_given)
{
    expect_nonfinite_result(6.0, 2.0, [](scalar_t) { return nan_value; });
}

// a rule failure from a nested quadrature keeps its own operation and interval
TEST_P(quadrature_rule_invalid_result_test_t, propagates_nested_rule_failure_unchanged)
{
    auto const nested = error_t{
        .reason = rule_error_reason_t::error_not_finite,
        .operation = operation_t::estimate,
        .left = 8.0,
        .right = 9.0,
    };
    EXPECT_CALL(mock_integrand, call).WillOnce(throw_diagnostic_t{nested});

    EXPECT_THAT(
        [&] { static_cast<void>(evaluate(GetParam(), 2.0, 6.0, integrand)); }, throws_diagnostic<error_t>(nested));
}

INSTANTIATE_TEST_SUITE_P(operations, quadrature_rule_invalid_result_test_t, ValuesIn(operations));

struct quadrature_rule_overflow_test_t : quadrature_rule_test_t
{
    using error_t = rule_error_t<scalar_t>;

    // loads the center and G7 nodes of [0, 2], which G7 weighs about twice as heavily as K15 does
    static auto g7_only_overflow(scalar_t x) -> scalar_t
    {
        if (x == 1.0) return max_value;
        auto const offset = abs(x - 1.0);
        auto const is_g7_node
            = near(offset, 0.405845151377397) || near(offset, 0.741531185599394) || near(offset, 0.949107912342759);
        return is_g7_node ? max_value / 2 : scalar_t{0};
    }
};

TEST_F(quadrature_rule_overflow_test_t, estimate_rejects_nonfinite_error_beside_finite_area)
{
    EXPECT_THAT([&] { static_cast<void>(sut.estimate(0.0, 2.0, g7_only_overflow)); },
        throws_diagnostic<error_t>(error_t{
            .reason = rule_error_reason_t::error_not_finite,
            .operation = operation_t::estimate,
            .left = 0.0,
            .right = 2.0,
        }));
}

TEST_F(quadrature_rule_overflow_test_t, integral_without_error_estimate_remains_valid)
{
    EXPECT_NEAR(sut.integrate(0.0, 2.0, g7_only_overflow) / max_value, 0.604, 1e-3);
}

// the exact area is 4 * max
TEST_F(quadrature_rule_overflow_test_t, integral_rejects_overflow_from_width)
{
    EXPECT_THAT([&] { static_cast<void>(sut.integrate(0.0, 16.0, [](scalar_t) { return max_value / 4; })); },
        throws_diagnostic<error_t>(Field(&error_t::reason, rule_error_reason_t::result_not_finite)));
}

TEST_F(quadrature_rule_overflow_test_t, mean_remains_valid_when_area_overflows)
{
    auto const mean = sut.average(0.0, 16.0, [](scalar_t) { return max_value / 4; });
    EXPECT_NEAR(mean / max_value, 0.25, 1e-15);
}

TEST_F(quadrature_rule_test_t, zero_width_mean_rejects_nonfinite_sample)
{
    using error_t = rule_error_t<scalar_t>;
    EXPECT_CALL(mock_integrand, call(2.0)).WillOnce(Return(nan_value));
    EXPECT_THAT([&] { sut.average(2.0, 2.0, integrand); },
        throws_diagnostic<error_t>(error_t{
            .reason = rule_error_reason_t::result_not_finite,
            .operation = operation_t::average,
            .left = 2.0,
            .right = 2.0,
        }));
}

// --------------------------------------------------------------------------------------------------------------------
// invalid intervals
// --------------------------------------------------------------------------------------------------------------------

constexpr auto denorm_value = std::numeric_limits<scalar_t>::denorm_min();

struct invalid_interval_case_t
{
    char const* name;
    scalar_t left;
    scalar_t right;
    rule_error_reason_t reason;
};

struct quadrature_rule_invalid_interval_test_t : quadrature_rule_test_t, WithParamInterface<invalid_interval_case_t>
{
    // bounds are not compared here because a NaN bound never equals itself
    auto expect_rejected_before_sampling(operation_t operation) const -> void
    {
        using error_t = rule_error_t<scalar_t>;
        EXPECT_THAT([&] { static_cast<void>(evaluate(operation, GetParam().left, GetParam().right, integrand)); },
            throws_diagnostic<error_t>(
                AllOf(Field(&error_t::reason, GetParam().reason), Field(&error_t::operation, operation))));
    }
};

TEST_P(quadrature_rule_invalid_interval_test_t, estimate_rejects_before_sampling)
{
    expect_rejected_before_sampling(operation_t::estimate);
}

TEST_P(quadrature_rule_invalid_interval_test_t, integrate_rejects_before_sampling)
{
    expect_rejected_before_sampling(operation_t::integrate);
}

TEST_P(quadrature_rule_invalid_interval_test_t, average_rejects_before_sampling)
{
    expect_rejected_before_sampling(operation_t::average);
}

invalid_interval_case_t const invalid_interval_cases[] = {
    {"nan_left", nan_value, 1.0, rule_error_reason_t::bound_not_finite},
    {"nan_right", 1.0, nan_value, rule_error_reason_t::bound_not_finite},
    {"infinite_left", -inf_value, 1.0, rule_error_reason_t::bound_not_finite},
    {"infinite_right", 1.0, inf_value, rule_error_reason_t::bound_not_finite},
    {"equal_infinities", inf_value, inf_value, rule_error_reason_t::bound_not_finite},
    {"width_overflow", -max_value, max_value, rule_error_reason_t::width_not_finite},
    {"reversed_width_overflow", max_value, -max_value, rule_error_reason_t::width_not_finite},
};
INSTANTIATE_TEST_SUITE_P(intervals, quadrature_rule_invalid_interval_test_t, ValuesIn(invalid_interval_cases),
    test_name_generator_t<invalid_interval_case_t>{});

struct collapsed_interval_case_t
{
    char const* name;
    scalar_t left;
    scalar_t right;
};

struct quadrature_rule_collapsed_interval_test_t : quadrature_rule_test_t, WithParamInterface<collapsed_interval_case_t>
{
    auto expect_underflow_before_sampling(operation_t operation) const -> void
    {
        using error_t = rule_error_t<scalar_t>;
        EXPECT_THAT([&] { static_cast<void>(evaluate(operation, GetParam().left, GetParam().right, integrand)); },
            throws_diagnostic<error_t>(error_t{
                .reason = rule_error_reason_t::half_width_underflow,
                .operation = operation,
                .left = GetParam().left,
                .right = GetParam().right,
            }));
    }
};

TEST_P(quadrature_rule_collapsed_interval_test_t, estimate_rejects_before_sampling)
{
    expect_underflow_before_sampling(operation_t::estimate);
}

TEST_P(quadrature_rule_collapsed_interval_test_t, integrate_rejects_before_sampling)
{
    expect_underflow_before_sampling(operation_t::integrate);
}

TEST_P(quadrature_rule_collapsed_interval_test_t, mean_does_not_depend_on_half_width)
{
    EXPECT_NEAR(sut.average(GetParam().left, GetParam().right, [](scalar_t) { return 5.0; }), 5.0, 1e-14);
}

// the smallest spacing is shared by every coordinate below twice the smallest normal value
collapsed_interval_case_t const collapsed_interval_cases[] = {
    {"above_zero", 0.0, denorm_value},
    {"above_zero_reversed", denorm_value, 0.0},
    {"below_zero", -denorm_value, 0.0},
    {"above_smallest_normal", std::numeric_limits<scalar_t>::min(),
        std::numeric_limits<scalar_t>::min() + denorm_value},
};
INSTANTIATE_TEST_SUITE_P(intervals, quadrature_rule_collapsed_interval_test_t, ValuesIn(collapsed_interval_cases),
    test_name_generator_t<collapsed_interval_case_t>{});

TEST_F(quadrature_rule_test_t, narrowest_interval_with_half_width_integrates)
{
    EXPECT_EQ(sut.integrate(0.0, 2 * denorm_value, [](scalar_t) { return 1.0; }), 2 * denorm_value);
}

TEST_F(quadrature_rule_test_t, widest_interval_with_finite_width_integrates)
{
    EXPECT_NEAR(sut.integrate(-max_value / 2, max_value / 2, [](scalar_t) { return 0.5; }) / max_value, 0.5, 1e-15);
}

// --------------------------------------------------------------------------------------------------------------------
// sample geometry
// --------------------------------------------------------------------------------------------------------------------

// moves by a number of representable values, toward negative infinity when negative
auto step(scalar_t x, int_t count) -> scalar_t
{
    for (; count > 0; --count) x = std::nextafter(x, inf_value);
    for (; count < 0; ++count) x = std::nextafter(x, -inf_value);
    return x;
}

struct quadrature_rule_geometry_test_t : quadrature_rule_test_t
{
    // gathers sample coordinates in increasing order
    auto samples(operation_t operation, scalar_t left, scalar_t right) const -> std::vector<scalar_t>
    {
        auto result = std::vector<scalar_t>{};
        auto const record = [&](scalar_t x) {
            result.push_back(x);
            return scalar_t{1};
        };
        static_cast<void>(evaluate(operation, left, right, record));
        std::ranges::sort(result);
        return result;
    }
};

// K15 nodes mapped onto [0, 1] in higher precision than scalar_t. Samples near zero keep their relative accuracy.
TEST_F(quadrature_rule_geometry_test_t, samples_match_exact_nodes)
{
    EXPECT_THAT(samples(operation_t::integrate, 0.0, 1.0),
        ElementsAre(DoubleEq(0.00427231443959368040), DoubleEq(0.02544604382862073774),
            DoubleEq(0.06756778832011546361), DoubleEq(0.12923440720030278007), DoubleEq(0.20695638226615443485),
            DoubleEq(0.29707742431130141655), DoubleEq(0.39610752249605076620), DoubleEq(0.5),
            DoubleEq(0.60389247750394923380), DoubleEq(0.70292257568869858345), DoubleEq(0.79304361773384556515),
            DoubleEq(0.87076559279969721993), DoubleEq(0.93243221167988453639), DoubleEq(0.97455395617137926226),
            DoubleEq(0.99572768556040631960)));
}

TEST_F(quadrature_rule_geometry_test_t, samples_of_ordinary_interval_are_distinct_and_interior)
{
    auto const left = scalar_t{2};
    auto const right = step(left, 1024);
    auto const actual = samples(operation_t::estimate, left, right);

    EXPECT_THAT(actual, Each(AllOf(Gt(left), Lt(right))));
    EXPECT_EQ(std::ranges::adjacent_find(actual), actual.end());
}

struct containment_case_t
{
    char const* name;
    scalar_t left;
    scalar_t right;
};

struct quadrature_rule_containment_test_t : quadrature_rule_geometry_test_t, WithParamInterface<containment_case_t>
{
    auto expect_contained(scalar_t left, scalar_t right) const -> void
    {
        for (auto const operation : operations)
        {
            EXPECT_THAT(samples(operation, left, right), Each(AllOf(Ge(min(left, right)), Le(max(left, right)))))
                << operation_name(operation);
        }
    }
};

TEST_P(quadrature_rule_containment_test_t, samples_stay_inside_interval)
{
    expect_contained(GetParam().left, GetParam().right);
}

TEST_P(quadrature_rule_containment_test_t, samples_stay_inside_reversed_interval)
{
    expect_contained(GetParam().right, GetParam().left);
}

TEST_P(quadrature_rule_containment_test_t, samples_stay_inside_mirrored_interval)
{
    expect_contained(-GetParam().right, -GetParam().left);
}

// Spacing doubles at a power of two, where a rounded midpoint plus or minus an offset once left the interval. The case
// that spans 85 representable steps is the widest one known to have done so among normal values.
containment_case_t const containment_cases[] = {
    {"adjacent_above_2", 2.0, step(2.0, 1)},
    {"adjacent_below_2", step(2.0, -1), 2.0},
    {"adjacent_above_3", 3.0, step(3.0, 1)},
    {"adjacent_above_64", 64.0, step(64.0, 1)},
    {"adjacent_above_4096", 4096.0, step(4096.0, 1)},
    {"two_steps_across_2", step(2.0, -1), step(2.0, 1)},
    {"three_steps_above_2", 2.0, step(2.0, 3)},
    {"85_steps_across_2", step(2.0, -56), step(2.0, 29)},
    {"two_subnormal_steps", 0.0, 2 * denorm_value},
    {"three_subnormal_steps", 0.0, 3 * denorm_value},
    {"across_smallest_normal", step(std::numeric_limits<scalar_t>::min(), -3),
        step(std::numeric_limits<scalar_t>::min(), 4)},
    {"ordinary", 0.0, 256.0},
    {"nearly_widest", -max_value / 2, max_value / 2},
};
INSTANTIATE_TEST_SUITE_P(intervals, quadrature_rule_containment_test_t, ValuesIn(containment_cases),
    test_name_generator_t<containment_case_t>{});

// float32 is included because the classification is generic over the rule's scalar type, and its coarse spacing puts
// transitions at the same step counts as wider types; float128 is instantiated by the float128 target
using resolution_scalar_types_t = Types<float32_t, float64_t>;
INSTANTIATE_TYPED_TEST_SUITE_P(scalar_types, quadrature_rule_resolution_test_t, resolution_scalar_types_t);

// [k, next(k)] lies wholly on the upper side of a step that takes its upper value at k
TEST_F(quadrature_rule_geometry_test_t, interval_above_step_samples_only_its_own_side)
{
    auto const left = scalar_t{2};
    auto const right = step(left, 1);
    EXPECT_DOUBLE_EQ(
        sut.integrate(left, right, [=](scalar_t x) { return x < left ? 1.0 : 2.0; }), 2.0 * (right - left));
}

} // namespace
} // namespace crv::quadrature::rules
