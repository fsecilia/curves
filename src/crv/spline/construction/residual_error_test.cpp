// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "residual_error.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <concepts>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using x_t = fixed_t<int64_t, 52>;
using limits_t = std::numeric_limits<scalar_t>;
using reason_t = residual_error_reason_t;
using error_t = residual_error_t<scalar_t, x_t>;
using exception_t = residual_exception_t<scalar_t, x_t>;

static_assert(std::derived_from<exception_t, std::runtime_error>);
static_assert(std::is_nothrow_copy_constructible_v<error_t>);

// each scalar and fixed type has its own exception
static_assert(!std::same_as<exception_t, residual_exception_t<float32_t, x_t>>);
static_assert(!std::same_as<exception_t, residual_exception_t<scalar_t, fixed_t<int64_t, 45>>>);

static_assert(error_name(reason_t::standard_node_invalid) == "standard_node_invalid");
static_assert(error_name(reason_t::approximation_not_finite) == "approximation_not_finite");
static_assert(error_name(reason_t::metric_error_invalid) == "metric_error_invalid");
static_assert(error_name(reason_t::weight_invalid) == "weight_invalid");
static_assert(error_name(reason_t::weighted_error_not_finite) == "weighted_error_not_finite");
static_assert(error_name(reason_t::published_metric_error_invalid) == "published_metric_error_invalid");
static_assert(error_name(reason_t::published_weighted_error_invalid) == "published_weighted_error_invalid");
static_assert(error_name(reason_t::published_scale_invalid) == "published_scale_invalid");

struct residual_error_test_t : Test
{
    static constexpr auto left = x_t{2};
    static constexpr auto right = x_t{4};
    static constexpr auto sample = x_t{3};

    static constexpr auto sample_error = error_t{
        .reason = reason_t::metric_error_invalid,
        .left = left,
        .right = right,
        .sample = sample,
        .value = -0.5,
    };
    static constexpr auto unsampled_error = error_t{
        .reason = reason_t::standard_node_invalid,
        .left = left,
        .right = right,
        .sample = std::nullopt,
        .value = 1.5,
    };
};

TEST_F(residual_error_test_t, message_describes_value_sample_and_interval)
{
    EXPECT_EQ(diagnostic_message(sample_error),
        "residual measurement failed: metric_error_invalid value -0.5 at 13510798882111488 (3) over "
        "[9007199254740992 (2), 18014398509481984 (4)]");
}

TEST_F(residual_error_test_t, message_omits_absent_sample)
{
    EXPECT_EQ(diagnostic_message(unsampled_error),
        "residual measurement failed: standard_node_invalid value 1.5 over "
        "[9007199254740992 (2), 18014398509481984 (4)]");
}

TEST_F(residual_error_test_t, message_distinguishes_coordinates_that_round_to_the_same_scalar)
{
    auto error = sample_error;
    error.sample = left + x_t::literal(1);
    error.right = error.sample.value();
    EXPECT_EQ(diagnostic_message(error),
        "residual measurement failed: metric_error_invalid value -0.5 at 9007199254740993 (2) over "
        "[9007199254740992 (2), 9007199254740993 (2)]");
}

TEST_F(residual_error_test_t, message_describes_nonfinite_value)
{
    auto error = sample_error;
    error.value = limits_t::infinity();
    EXPECT_EQ(diagnostic_message(error),
        "residual measurement failed: metric_error_invalid value inf at 13510798882111488 (3) over "
        "[9007199254740992 (2), 18014398509481984 (4)]");
}

TEST_F(residual_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = exception_t{sample_error};
    EXPECT_EQ(exception.diagnostic(), sample_error);
    EXPECT_EQ(exception.what(), diagnostic_message(sample_error));
}

//
// standard nodes
//

struct residual_valid_node_case_t
{
    char const* name;
    scalar_t node;
};

struct residual_valid_node_test_t : residual_error_test_t, WithParamInterface<residual_valid_node_case_t>
{};

TEST_P(residual_valid_node_test_t, accepts)
{
    EXPECT_NO_THROW(require_standard_node(GetParam().node, left, right));
}

residual_valid_node_case_t const residual_valid_node_cases[] = {
    {"smallest_subnormal", limits_t::denorm_min()},
    {"half", 0.5},
    {"largest_below_one", 1.0 - limits_t::epsilon() / 2},
};
INSTANTIATE_TEST_SUITE_P(cases, residual_valid_node_test_t, ValuesIn(residual_valid_node_cases),
    test_name_generator_t<residual_valid_node_case_t>{});

struct residual_invalid_node_test_t : residual_error_test_t, WithParamInterface<residual_valid_node_case_t>
{};

TEST_P(residual_invalid_node_test_t, rejects)
{
    auto const node = GetParam().node;
    EXPECT_THAT([&] { require_standard_node(node, left, right); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, reason_t::standard_node_invalid),
            Field(&error_t::left, left), Field(&error_t::right, right), Field(&error_t::sample, std::nullopt))));
}

// NaN does not compare equal to itself, so the value is checked by the cases that can compare
residual_valid_node_case_t const residual_invalid_node_cases[] = {
    {"nan", limits_t::quiet_NaN()},
    {"negative_infinity", -limits_t::infinity()},
    {"lowest", limits_t::lowest()},
    {"negative", -0.25},
    {"negative_zero", -0.0},
    {"zero", 0.0},
    {"one", 1.0},
    {"above_one", 1.25},
    {"max", limits_t::max()},
    {"positive_infinity", limits_t::infinity()},
};
INSTANTIATE_TEST_SUITE_P(cases, residual_invalid_node_test_t, ValuesIn(residual_invalid_node_cases),
    test_name_generator_t<residual_valid_node_case_t>{});

TEST_F(residual_error_test_t, rejected_node_carries_value)
{
    EXPECT_THAT([] { require_standard_node(scalar_t{1.5}, left, right); }, throws_diagnostic<error_t>(unsampled_error));
}

//
// measured values
//

struct residual_value_case_t
{
    char const* name;
    scalar_t value;
};

struct residual_finite_value_test_t : residual_error_test_t, WithParamInterface<residual_value_case_t>
{};

TEST_P(residual_finite_value_test_t, finite_measurement_returns_value)
{
    auto const value = GetParam().value;
    EXPECT_EQ(require_finite_measurement(value, reason_t::approximation_not_finite, left, right, sample), value);
}

// finite measurements keep their sign
residual_value_case_t const residual_finite_value_cases[] = {
    {"lowest", limits_t::lowest()},
    {"negative", -2.5},
    {"negative_zero", -0.0},
    {"zero", 0.0},
    {"max", limits_t::max()},
};
INSTANTIATE_TEST_SUITE_P(cases, residual_finite_value_test_t, ValuesIn(residual_finite_value_cases),
    test_name_generator_t<residual_value_case_t>{});

struct residual_nonnegative_value_test_t : residual_error_test_t, WithParamInterface<residual_value_case_t>
{};

TEST_P(residual_nonnegative_value_test_t, nonnegative_measurement_returns_value)
{
    auto const value = GetParam().value;
    EXPECT_EQ(require_nonnegative_measurement(value, reason_t::metric_error_invalid, left, right, sample), value);
}

residual_value_case_t const residual_nonnegative_value_cases[] = {
    {"negative_zero", -0.0},
    {"zero", 0.0},
    {"smallest_subnormal", limits_t::denorm_min()},
    {"max", limits_t::max()},
};
INSTANTIATE_TEST_SUITE_P(cases, residual_nonnegative_value_test_t, ValuesIn(residual_nonnegative_value_cases),
    test_name_generator_t<residual_value_case_t>{});

TEST_F(residual_error_test_t, nonnegative_measurement_rejects_negative_finite)
{
    EXPECT_THAT(
        [] { require_nonnegative_measurement(scalar_t{-0.5}, reason_t::metric_error_invalid, left, right, sample); },
        throws_diagnostic<error_t>(sample_error));
}

TEST_F(residual_error_test_t, nonnegative_measurement_rejects_smallest_negative)
{
    auto expected = sample_error;
    expected.value = -limits_t::denorm_min();
    EXPECT_THAT(
        [&] { require_nonnegative_measurement(expected.value, reason_t::metric_error_invalid, left, right, sample); },
        throws_diagnostic<error_t>(expected));
}

TEST_F(residual_error_test_t, measurement_carries_reason_and_absent_sample)
{
    auto expected = sample_error;
    expected.reason = reason_t::published_scale_invalid;
    expected.sample = std::nullopt;
    EXPECT_THAT([&] { require_nonnegative_measurement(expected.value, expected.reason, left, right, std::nullopt); },
        throws_diagnostic<error_t>(expected));
}

struct residual_nonfinite_test_t : residual_error_test_t, WithParamInterface<residual_value_case_t>
{
    // NaN payloads do not compare equal, so the rejected value is matched by classification
    static auto matches(reason_t reason) -> Matcher<error_t const&>
    {
        return AllOf(Field(&error_t::reason, reason), Field(&error_t::left, left), Field(&error_t::right, right),
            Field(&error_t::sample, sample),
            Field(&error_t::value, Not(Truly([](scalar_t v) { return std::isfinite(v); }))));
    }
};

TEST_P(residual_nonfinite_test_t, finite_measurement_rejects)
{
    EXPECT_THAT(
        [] { require_finite_measurement(GetParam().value, reason_t::approximation_not_finite, left, right, sample); },
        throws_diagnostic<error_t>(matches(reason_t::approximation_not_finite)));
}

TEST_P(residual_nonfinite_test_t, nonnegative_measurement_rejects)
{
    EXPECT_THAT(
        [] { require_nonnegative_measurement(GetParam().value, reason_t::weight_invalid, left, right, sample); },
        throws_diagnostic<error_t>(matches(reason_t::weight_invalid)));
}

residual_value_case_t const residual_nonfinite_cases[] = {
    {"nan", limits_t::quiet_NaN()},
    {"negative_nan", -limits_t::quiet_NaN()},
    {"positive_infinity", limits_t::infinity()},
    {"negative_infinity", -limits_t::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, residual_nonfinite_test_t, ValuesIn(residual_nonfinite_cases),
    test_name_generator_t<residual_value_case_t>{});

} // namespace
} // namespace crv::spline
