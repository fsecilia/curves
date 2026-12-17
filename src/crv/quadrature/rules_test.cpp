// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "rules.hpp"
#include <crv/math/abs.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <numbers>
#include <numeric>
#include <utility>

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
                    EXPECT_CALL(mock_integrand, call(AnyOf(center + offset, center - offset)))
                        .After(previous)
                        .WillOnce(Return(sample))
                        .WillOnce(Throw(failure));
                }
                else
                {
                    EXPECT_CALL(mock_integrand, call(AnyOf(center + offset, center - offset)))
                        .After(previous)
                        .WillOnce(Throw(failure));
                }
                return;
            }
            ExpectationSet pair;
            pair += EXPECT_CALL(mock_integrand, call(center + offset)).After(previous).WillOnce(Return(sample));
            pair += EXPECT_CALL(mock_integrand, call(center - offset)).After(previous).WillOnce(Return(sample));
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

} // namespace
} // namespace crv::quadrature::rules
