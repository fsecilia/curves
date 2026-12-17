// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_tolerance_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::spline {
namespace {

using scalar_t = float_t;

static_assert(std::derived_from<gain_tolerance_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(gain_tolerance_error_reason_t::gain_tolerance_not_finite) == "gain_tolerance_not_finite");
static_assert(error_name(gain_tolerance_error_reason_t::gain_tolerance_not_positive) == "gain_tolerance_not_positive");
static_assert(
    error_name(gain_tolerance_error_reason_t::integral_tolerance_not_finite) == "integral_tolerance_not_finite");
static_assert(error_name(gain_tolerance_error_reason_t::integral_tolerance_rounds_to_zero)
    == "integral_tolerance_rounds_to_zero");

struct gain_tolerance_error_test_t : Test
{
    static constexpr auto error = gain_tolerance_error_t<scalar_t>{
        .reason = gain_tolerance_error_reason_t::gain_tolerance_not_positive,
        .domain_end = 256.0,
        .gain_tolerance = -0.5,
    };
};

TEST_F(gain_tolerance_error_test_t, message_describes_reason_and_factors)
{
    EXPECT_EQ(
        diagnostic_message(error), "gain tolerance -0.5 rejected for domain end 256: gain_tolerance_not_positive");
}

TEST_F(gain_tolerance_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = gain_tolerance_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "gain tolerance -0.5 rejected for domain end 256: gain_tolerance_not_positive");
}

} // namespace
} // namespace crv::spline
