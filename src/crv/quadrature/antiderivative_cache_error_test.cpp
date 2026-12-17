// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "antiderivative_cache_error.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;
using reason_t = antiderivative_cache_error_reason_t;

static_assert(std::derived_from<antiderivative_cache_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(reason_t::boundary_not_finite) == "boundary_not_finite");
static_assert(error_name(reason_t::boundary_not_increasing) == "boundary_not_increasing");
static_assert(error_name(reason_t::area_not_finite) == "area_not_finite");
static_assert(error_name(reason_t::error_not_finite) == "error_not_finite");
static_assert(error_name(reason_t::error_negative) == "error_negative");
static_assert(error_name(reason_t::area_total_not_finite) == "area_total_not_finite");
static_assert(error_name(reason_t::error_total_not_finite) == "error_total_not_finite");

struct antiderivative_cache_error_test_t : Test
{
    static constexpr auto error = antiderivative_cache_error_t<scalar_t>{
        .reason = reason_t::area_total_not_finite,
        .left = 1.5,
        .right = 2.0,
    };
};

TEST_F(antiderivative_cache_error_test_t, message_describes_reason_and_segment)
{
    EXPECT_EQ(diagnostic_message(error),
        "antiderivative cache construction failed: area_total_not_finite at segment [1.5, 2]");
}

TEST_F(antiderivative_cache_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = antiderivative_cache_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(
        exception.what(), "antiderivative cache construction failed: area_total_not_finite at segment [1.5, 2]");
}

} // namespace
} // namespace crv::quadrature
