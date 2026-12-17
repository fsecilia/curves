// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "rule_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;

static_assert(std::derived_from<rule_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(rule_error_reason_t::bound_not_finite) == "bound_not_finite");
static_assert(error_name(rule_error_reason_t::width_not_finite) == "width_not_finite");
static_assert(error_name(rule_error_reason_t::half_width_underflow) == "half_width_underflow");
static_assert(error_name(rule_error_reason_t::result_not_finite) == "result_not_finite");
static_assert(error_name(rule_error_reason_t::error_not_finite) == "error_not_finite");

static_assert(operation_name(rule_operation_t::estimate) == "estimate");
static_assert(operation_name(rule_operation_t::integrate) == "integrate");
static_assert(operation_name(rule_operation_t::average) == "average");

struct rule_error_test_t : Test
{
    static constexpr auto error = rule_error_t<scalar_t>{
        .reason = rule_error_reason_t::result_not_finite,
        .operation = rule_operation_t::average,
        .left = 2.5,
        .right = -1.0,
    };
};

TEST_F(rule_error_test_t, message_describes_operation_reason_and_bounds)
{
    EXPECT_EQ(diagnostic_message(error), "quadrature average failed: result_not_finite over [2.5, -1]");
}

TEST_F(rule_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = rule_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "quadrature average failed: result_not_finite over [2.5, -1]");
}

} // namespace
} // namespace crv::quadrature
