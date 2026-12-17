// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "antiderivative_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;
using reason_t = antiderivative_error_reason_t;
using operation_t = antiderivative_operation_t;

static_assert(std::derived_from<antiderivative_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(reason_t::coordinate_not_finite) == "coordinate_not_finite");
static_assert(error_name(reason_t::coordinate_outside_domain) == "coordinate_outside_domain");
static_assert(error_name(reason_t::input_tangent_not_finite) == "input_tangent_not_finite");
static_assert(error_name(reason_t::integral_not_finite) == "integral_not_finite");
static_assert(error_name(reason_t::integrand_not_finite) == "integrand_not_finite");
static_assert(error_name(reason_t::tangent_not_finite) == "tangent_not_finite");
static_assert(error_name(reason_t::prefix_mean_not_finite) == "prefix_mean_not_finite");
static_assert(error_name(reason_t::mean_not_finite) == "mean_not_finite");

static_assert(operation_name(operation_t::integral) == "integral");
static_assert(operation_name(operation_t::jet) == "jet");
static_assert(operation_name(operation_t::derivative) == "derivative");
static_assert(operation_name(operation_t::mean) == "mean");

struct antiderivative_error_test_t : Test
{
    static constexpr auto error = antiderivative_error_t<scalar_t>{
        .reason = reason_t::prefix_mean_not_finite,
        .operation = operation_t::mean,
        .coordinate = 2.5,
    };
};

TEST_F(antiderivative_error_test_t, message_describes_operation_reason_and_coordinate)
{
    EXPECT_EQ(diagnostic_message(error), "antiderivative mean failed: prefix_mean_not_finite at 2.5");
}

TEST_F(antiderivative_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = antiderivative_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "antiderivative mean failed: prefix_mean_not_finite at 2.5");
}

} // namespace
} // namespace crv::quadrature
