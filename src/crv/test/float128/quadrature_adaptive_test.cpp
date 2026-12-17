// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises adaptive quadrature beyond the precision of crv::float_t
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/math/abs.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <gmock/gmock.h>
#include <limits>

namespace crv::quadrature {
namespace {

struct float128_adaptive_quadrature_test_t : Test
{
    using scalar_t = float128_t;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    factory_t factory;
};

TEST_F(float128_adaptive_quadrature_test_t, integrates_beyond_double_precision)
{
    auto const result = factory([](scalar_t x) { return 1.0Q / (1.0Q + x); }, 1.0Q, 1e-28Q);
    EXPECT_FALSE(result.receipt.refinement_limited);
    EXPECT_TRUE(abs(result.antiderivative(1.0Q) - 0x1.62e42fefa39ef35793c7673007e6p-1Q) < 1e-28Q);
}

TEST_F(float128_adaptive_quadrature_test_t, rejects_invalid_tolerance)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    EXPECT_THAT([&] { static_cast<void>(factory([](scalar_t) { return 1.0Q; }, 1.0Q, limits_t::infinity())); },
        throws_diagnostic<error_t>(Field(&error_t::reason, adaptive_argument_error_reason_t::tolerance_not_finite)));
}

TEST_F(float128_adaptive_quadrature_test_t, rejects_gain_tolerance_at_its_own_range)
{
    using error_t = spline::gain_tolerance_error_t<scalar_t>;
    EXPECT_THAT(
        [] {
            static_cast<void>(spline::gain_tolerance_to_integral_tolerance(scalar_t{0.25Q}, limits_t::denorm_min()));
        },
        throws_diagnostic<error_t>(
            Field(&error_t::reason, spline::gain_tolerance_error_reason_t::integral_tolerance_rounds_to_zero)));
}

// only the left child of [0, 4] samples the spike at 1
TEST_F(float128_adaptive_quadrature_test_t, rejects_area_sum_overflow_at_its_own_range)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const integrand = [](scalar_t x) { return (x == 1.0Q ? 0.95Q : 0.225Q) * limits_t::max(); };
    EXPECT_THAT([&] { static_cast<void>(factory(integrand, 4.0Q, 1e-28Q)); },
        throws_diagnostic<error_t>(Field(&error_t::reason, adaptive_error_reason_t::area_sum_not_finite)));
}

// adjacent float64 values still have scalars between them at this precision
TEST_F(float128_adaptive_quadrature_test_t, splits_interval_that_float64_cannot)
{
    auto const knots = std::array{scalar_t{3.0Q}, scalar_t{3.0Q + 0x1p-51Q}};
    EXPECT_FALSE(factory([](scalar_t x) { return x; }, 4.0Q, 1e-28Q, knots).receipt.refinement_limited);
}

TEST_F(float128_adaptive_quadrature_test_t, reports_unsplittable_interval_at_its_own_spacing)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const knots = std::array{scalar_t{3.0Q}, scalar_t{3.0Q + 0x1p-111Q}};
    EXPECT_THAT([&] { static_cast<void>(factory([](scalar_t x) { return x; }, 4.0Q, 1e-28Q, knots)); },
        throws_diagnostic<error_t>(Field(&error_t::reason, adaptive_error_reason_t::no_interior_midpoint)));
}

} // namespace
} // namespace crv::quadrature
