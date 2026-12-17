// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "segment_polynomial_error.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using x_t = fixed_t<int64_t, 52>;
using cubic_t = crv::cubic_t<scalar_t>;
using limits_t = std::numeric_limits<scalar_t>;
using reason_t = segment_polynomial_error_reason_t;
using error_t = segment_polynomial_error_t<scalar_t, x_t>;
using exception_t = segment_polynomial_exception_t<scalar_t, x_t>;

static_assert(std::derived_from<exception_t, std::runtime_error>);
static_assert(std::is_nothrow_copy_constructible_v<error_t>);

// each scalar and fixed type has its own exception
static_assert(!std::same_as<exception_t, segment_polynomial_exception_t<float32_t, x_t>>);
static_assert(!std::same_as<exception_t, segment_polynomial_exception_t<scalar_t, fixed_t<int64_t, 45>>>);

static_assert(error_name(reason_t::left_tangent_not_finite) == "left_tangent_not_finite");
static_assert(error_name(reason_t::right_tangent_not_finite) == "right_tangent_not_finite");
static_assert(error_name(reason_t::normalized_coefficient_not_finite) == "normalized_coefficient_not_finite");
static_assert(error_name(reason_t::local_coefficient_not_finite) == "local_coefficient_not_finite");

struct segment_polynomial_error_test_t : Test
{
    static constexpr auto left = x_t{2};
    static constexpr auto right = x_t{4};

    static constexpr auto coefficient_error = error_t{
        .reason = reason_t::local_coefficient_not_finite,
        .degree = 3,
        .left = left,
        .right = right,
    };
    static constexpr auto tangent_error = error_t{
        .reason = reason_t::left_tangent_not_finite,
        .degree = std::nullopt,
        .left = left,
        .right = right,
    };
};

TEST_F(segment_polynomial_error_test_t, message_describes_coefficient_and_interval)
{
    EXPECT_EQ(diagnostic_message(coefficient_error),
        "segment polynomial failed: local_coefficient_not_finite at degree 3 over "
        "[9007199254740992 (2), 18014398509481984 (4)]");
}

TEST_F(segment_polynomial_error_test_t, message_omits_degree_for_tangent)
{
    EXPECT_EQ(diagnostic_message(tangent_error),
        "segment polynomial failed: left_tangent_not_finite over [9007199254740992 (2), 18014398509481984 (4)]");
}

TEST_F(segment_polynomial_error_test_t, message_distinguishes_endpoints_that_round_to_the_same_scalar)
{
    auto error = coefficient_error;
    error.right = left + x_t::literal(1);
    EXPECT_EQ(diagnostic_message(error),
        "segment polynomial failed: local_coefficient_not_finite at degree 3 over "
        "[9007199254740992 (2), 9007199254740993 (2)]");
}

TEST_F(segment_polynomial_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = exception_t{tangent_error};
    EXPECT_EQ(exception.diagnostic(), tangent_error);
    EXPECT_EQ(exception.what(), diagnostic_message(tangent_error));
}

// every finite value is ordinary, whatever its sign or size
TEST_F(segment_polynomial_error_test_t, accepts_signed_zero_and_extreme_tangents)
{
    EXPECT_NO_THROW(require_finite_tangents(scalar_t{0}, scalar_t{-2.5}, left, right));
    EXPECT_NO_THROW(require_finite_tangents(limits_t::max(), limits_t::lowest(), left, right));
}

TEST_F(segment_polynomial_error_test_t, accepts_signed_zero_and_extreme_coefficients)
{
    EXPECT_NO_THROW(require_finite_coefficients(
        cubic_t{limits_t::lowest(), -2.5, 0.0, limits_t::max()}, reason_t::local_coefficient_not_finite, left, right));
}

TEST_F(segment_polynomial_error_test_t, left_tangent_takes_precedence_over_right)
{
    EXPECT_THAT([] { require_finite_tangents(limits_t::infinity(), limits_t::quiet_NaN(), left, right); },
        throws_diagnostic<error_t>(tangent_error));
}

TEST_F(segment_polynomial_error_test_t, highest_degree_takes_precedence)
{
    auto const cubic = cubic_t{1.0, limits_t::infinity(), limits_t::quiet_NaN(), 1.0};
    auto expected = coefficient_error;
    expected.degree = 2;
    EXPECT_THAT([&] { require_finite_coefficients(cubic, expected.reason, left, right); },
        throws_diagnostic<error_t>(expected));
}

struct nonfinite_value_case_t
{
    char const* name;
    scalar_t value;
};

struct segment_polynomial_nonfinite_value_test_t : segment_polynomial_error_test_t,
                                                   WithParamInterface<nonfinite_value_case_t>
{};

TEST_P(segment_polynomial_nonfinite_value_test_t, rejects_left_tangent)
{
    EXPECT_THAT([] { require_finite_tangents(GetParam().value, scalar_t{1}, left, right); },
        throws_diagnostic<error_t>(tangent_error));
}

TEST_P(segment_polynomial_nonfinite_value_test_t, rejects_right_tangent)
{
    auto expected = tangent_error;
    expected.reason = reason_t::right_tangent_not_finite;
    EXPECT_THAT([] { require_finite_tangents(scalar_t{1}, GetParam().value, left, right); },
        throws_diagnostic<error_t>(expected));
}

TEST_P(segment_polynomial_nonfinite_value_test_t, rejects_coefficient)
{
    auto const cubic = cubic_t{GetParam().value, 1.0, 1.0, 1.0};
    EXPECT_THAT([&] { require_finite_coefficients(cubic, coefficient_error.reason, left, right); },
        throws_diagnostic<error_t>(coefficient_error));
}

nonfinite_value_case_t const nonfinite_value_cases[] = {
    {"nan", limits_t::quiet_NaN()},
    {"positive_infinity", limits_t::infinity()},
    {"negative_infinity", -limits_t::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, segment_polynomial_nonfinite_value_test_t, ValuesIn(nonfinite_value_cases),
    test_name_generator_t<nonfinite_value_case_t>{});

struct coefficient_position_case_t
{
    std::size_t index;
    int_t degree;
};

struct segment_polynomial_coefficient_position_test_t : segment_polynomial_error_test_t,
                                                        WithParamInterface<coefficient_position_case_t>
{};

TEST_P(segment_polynomial_coefficient_position_test_t, reports_degree)
{
    auto cubic = cubic_t{1.0, 1.0, 1.0, 1.0};
    cubic[GetParam().index] = limits_t::infinity();
    auto expected = coefficient_error;
    expected.reason = reason_t::normalized_coefficient_not_finite;
    expected.degree = GetParam().degree;
    EXPECT_THAT([&] { require_finite_coefficients(cubic, expected.reason, left, right); },
        throws_diagnostic<error_t>(expected));
}

coefficient_position_case_t const coefficient_position_cases[] = {{0, 3}, {1, 2}, {2, 1}, {3, 0}};
INSTANTIATE_TEST_SUITE_P(
    positions, segment_polynomial_coefficient_position_test_t, ValuesIn(coefficient_position_cases));

} // namespace
} // namespace crv::spline
