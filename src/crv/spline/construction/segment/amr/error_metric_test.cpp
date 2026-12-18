// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "error_metric.hpp"
#include <crv/math/jet/jet.hpp>
#include <crv/test/test.hpp>
#include <limits>

namespace crv::spline {
namespace {

using scalar_t = float_t;

constexpr auto sut = error_metric_t{};

static_assert(abs(sut(5.0, 5.0) - 0.0) < 1e-9);
static_assert(abs(sut(5.0, 3.0) - 2.0) < 1e-9);
static_assert(abs(sut(3.0, 5.0) - 2.0) < 1e-9);

static_assert(abs(sut(5.0, -3.0) - 8.0) < 1e-9);
static_assert(abs(sut(-5.0, 3.0) - 8.0) < 1e-9);
static_assert(abs(sut(-5.0, -3.0) - 2.0) < 1e-9);

struct error_metric_test_t : Test
{
    using limits_t = std::numeric_limits<scalar_t>;
};

// the result is exposed to the owning estimator instead of being checked here
TEST_F(error_metric_test_t, opposite_sign_extremes_overflow_to_infinity)
{
    EXPECT_EQ(sut(limits_t::max(), limits_t::lowest()), limits_t::infinity());
}

TEST_F(error_metric_test_t, reversed_opposite_sign_extremes_overflow_to_infinity)
{
    EXPECT_EQ(sut(limits_t::lowest(), limits_t::max()), limits_t::infinity());
}

TEST_F(error_metric_test_t, extreme_same_sign_operands_are_finite)
{
    EXPECT_EQ(sut(limits_t::max(), limits_t::max()), scalar_t{0});
}

} // namespace
} // namespace crv::spline
