// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "adaptive_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;

static_assert(std::derived_from<adaptive_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(adaptive_error_reason_t::coarse_area_not_finite) == "coarse_area_not_finite");
static_assert(error_name(adaptive_error_reason_t::child_area_not_finite) == "child_area_not_finite");
static_assert(error_name(adaptive_error_reason_t::child_error_not_finite) == "child_error_not_finite");
static_assert(error_name(adaptive_error_reason_t::child_error_negative) == "child_error_negative");
static_assert(error_name(adaptive_error_reason_t::area_sum_not_finite) == "area_sum_not_finite");
static_assert(error_name(adaptive_error_reason_t::error_sum_not_finite) == "error_sum_not_finite");
static_assert(error_name(adaptive_error_reason_t::area_difference_not_finite) == "area_difference_not_finite");
static_assert(error_name(adaptive_error_reason_t::no_interior_midpoint) == "no_interior_midpoint");
static_assert(error_name(adaptive_error_reason_t::unresolved_parent_geometry) == "unresolved_parent_geometry");
static_assert(error_name(adaptive_error_reason_t::audit_samples_missing) == "audit_samples_missing");
static_assert(error_name(adaptive_error_reason_t::audit_sample_invalid) == "audit_sample_invalid");
static_assert(error_name(adaptive_error_reason_t::assessment_budget_exhausted) == "assessment_budget_exhausted");

struct adaptive_error_test_t : Test
{
    static constexpr auto error = adaptive_error_t<scalar_t>{
        .reason = adaptive_error_reason_t::area_sum_not_finite,
        .left = 1.5,
        .right = 2.0,
    };
};

TEST_F(adaptive_error_test_t, message_describes_reason_and_bounds)
{
    EXPECT_EQ(diagnostic_message(error), "adaptive quadrature failed: area_sum_not_finite over [1.5, 2]");
}

TEST_F(adaptive_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = adaptive_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "adaptive quadrature failed: area_sum_not_finite over [1.5, 2]");
}

} // namespace
} // namespace crv::quadrature
