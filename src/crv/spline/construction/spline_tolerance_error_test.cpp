// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "spline_tolerance_error.hpp"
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
using limits_t = std::numeric_limits<scalar_t>;
using reason_t = spline_tolerance_error_reason_t;
using error_t = spline_tolerance_error_t<scalar_t>;
using exception_t = spline_tolerance_exception_t<scalar_t>;

static_assert(std::derived_from<exception_t, std::runtime_error>);
static_assert(std::is_nothrow_copy_constructible_v<error_t>);
static_assert(!std::same_as<exception_t, spline_tolerance_exception_t<float32_t>>);

static_assert(error_name(reason_t::not_finite) == "not_finite");
static_assert(error_name(reason_t::negative) == "negative");

// valid constants are admitted at compile time
static_assert(admit_spline_tolerance(scalar_t{0}) == scalar_t{0});
static_assert(admit_spline_tolerance(scalar_t{2e-6}) == scalar_t{2e-6});
static_assert(admit_spline_tolerance(limits_t::max()) == limits_t::max());

struct spline_tolerance_error_test_t : Test
{
    static constexpr auto error = error_t{.reason = reason_t::negative, .tolerance = -0.5};
};

TEST_F(spline_tolerance_error_test_t, message_describes_reason_and_tolerance)
{
    EXPECT_EQ(diagnostic_message(error), "spline tolerance -0.5 rejected: negative");
}

TEST_F(spline_tolerance_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = exception_t{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "spline tolerance -0.5 rejected: negative");
}

TEST_F(spline_tolerance_error_test_t, admits_negative_zero)
{
    EXPECT_EQ(admit_spline_tolerance(scalar_t{-0.0}), scalar_t{0});
}

TEST_F(spline_tolerance_error_test_t, admits_smallest_subnormal)
{
    EXPECT_EQ(admit_spline_tolerance(limits_t::denorm_min()), limits_t::denorm_min());
}

TEST_F(spline_tolerance_error_test_t, rejects_negative_finite)
{
    EXPECT_THAT([] { admit_spline_tolerance(scalar_t{-0.5}); }, throws_diagnostic<error_t>(error));
}

TEST_F(spline_tolerance_error_test_t, rejects_smallest_negative)
{
    EXPECT_THAT([] { admit_spline_tolerance(-limits_t::denorm_min()); },
        throws_diagnostic<error_t>(error_t{.reason = reason_t::negative, .tolerance = -limits_t::denorm_min()}));
}

TEST_F(spline_tolerance_error_test_t, rejects_positive_infinity)
{
    EXPECT_THAT([] { admit_spline_tolerance(limits_t::infinity()); },
        throws_diagnostic<error_t>(error_t{.reason = reason_t::not_finite, .tolerance = limits_t::infinity()}));
}

TEST_F(spline_tolerance_error_test_t, negative_infinity_is_not_finite_rather_than_negative)
{
    EXPECT_THAT([] { admit_spline_tolerance(-limits_t::infinity()); },
        throws_diagnostic<error_t>(error_t{.reason = reason_t::not_finite, .tolerance = -limits_t::infinity()}));
}

// NaN payloads do not compare equal, so the value is matched by classification
TEST_F(spline_tolerance_error_test_t, rejects_nan)
{
    EXPECT_THAT([] { admit_spline_tolerance(limits_t::quiet_NaN()); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, reason_t::not_finite),
            Field(&error_t::tolerance, Truly([](scalar_t value) { return std::isnan(value); })))));
}

} // namespace
} // namespace crv::spline
