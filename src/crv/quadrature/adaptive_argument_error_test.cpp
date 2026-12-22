// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "adaptive_argument_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;

static_assert(std::derived_from<adaptive_argument_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(adaptive_argument_error_reason_t::tolerance_not_finite) == "tolerance_not_finite");
static_assert(error_name(adaptive_argument_error_reason_t::tolerance_not_positive) == "tolerance_not_positive");
static_assert(error_name(adaptive_argument_error_reason_t::depth_limit_negative) == "depth_limit_negative");
static_assert(error_name(adaptive_argument_error_reason_t::mean_tolerance_not_finite) == "mean_tolerance_not_finite");
static_assert(
    error_name(adaptive_argument_error_reason_t::mean_tolerance_not_positive) == "mean_tolerance_not_positive");
static_assert(error_name(adaptive_argument_error_reason_t::first_query_not_finite) == "first_query_not_finite");
static_assert(error_name(adaptive_argument_error_reason_t::first_query_not_positive) == "first_query_not_positive");
static_assert(error_name(adaptive_argument_error_reason_t::first_query_outside_domain) == "first_query_outside_domain");

struct adaptive_argument_error_test_t : Test
{
    static constexpr auto error = adaptive_argument_error_t<scalar_t>{
        .reason = adaptive_argument_error_reason_t::tolerance_not_positive,
        .tolerance = -0.5,
        .depth_limit = 64,
    };
};

TEST_F(adaptive_argument_error_test_t, message_describes_reason_and_arguments)
{
    EXPECT_EQ(diagnostic_message(error),
        "adaptive quadrature rejected: tolerance_not_positive; tolerance -0.5, depth limit 64");
}

TEST_F(adaptive_argument_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = adaptive_argument_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(
        exception.what(), "adaptive quadrature rejected: tolerance_not_positive; tolerance -0.5, depth limit 64");
}

TEST_F(adaptive_argument_error_test_t, message_includes_both_tolerances_when_auditing)
{
    auto audit_error = error;
    audit_error.reason = adaptive_argument_error_reason_t::mean_tolerance_not_positive;
    audit_error.tolerance = 0.25;
    audit_error.mean_tolerance = -0.5;
    EXPECT_EQ(diagnostic_message(audit_error),
        "adaptive quadrature rejected: mean_tolerance_not_positive; tolerance 0.25, depth limit 64, mean integrand tolerance -0.5");
}

TEST_F(adaptive_argument_error_test_t, message_includes_first_query_when_known)
{
    auto query_error = error;
    query_error.reason = adaptive_argument_error_reason_t::first_query_not_positive;
    query_error.tolerance = 0.25;
    query_error.mean_tolerance = 0.5;
    query_error.first_query = -0.125;
    EXPECT_EQ(diagnostic_message(query_error),
        "adaptive quadrature rejected: first_query_not_positive; tolerance 0.25, depth limit 64, mean integrand tolerance 0.5, first query -0.125");
}

} // namespace
} // namespace crv::quadrature
