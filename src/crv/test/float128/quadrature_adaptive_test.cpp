// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises adaptive quadrature beyond the precision of crv::float_t
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/math/abs.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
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

TEST_F(float128_adaptive_quadrature_test_t, integrates_monotone_polynomial_beyond_double_precision)
{
    monotone_antiderivative_factory_t<scalar_t> monotone_factory;
    auto const result = monotone_factory([](scalar_t x) { return 1.0Q + x * x; }, 1.0Q, 1e-28Q, 1e-28Q);
    EXPECT_FALSE(result.receipt.refinement_limited);
    EXPECT_TRUE(abs(result.antiderivative(1.0Q) - 4.0Q / 3.0Q) < 1e-28Q);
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

// one interior scalar splits the interval, but the rule's samples of it are unresolved at this spacing too
TEST_F(float128_adaptive_quadrature_test_t, reports_unresolved_interval_at_its_own_spacing)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const knots = std::array{scalar_t{3.0Q}, scalar_t{3.0Q + 0x1p-110Q}};
    EXPECT_THAT([&] { static_cast<void>(factory([](scalar_t x) { return x; }, 4.0Q, 1e-28Q, knots)); },
        throws_diagnostic<error_t>(error_t{
            .reason = adaptive_error_reason_t::unresolved_parent_geometry, .left = knots[0], .right = knots[1]}));
}

// a resolved interval whose halves are not is still accepted
TEST_F(float128_adaptive_quadrature_test_t, accepts_resolved_interval_with_unresolved_halves)
{
    auto const knots = std::array{scalar_t{3.0Q}, scalar_t{3.0Q + 150 * 0x1p-111Q}};
    auto const result = factory([](scalar_t x) { return x; }, 4.0Q, 1e-20Q, knots);
    EXPECT_TRUE(abs(result.antiderivative(4.0Q) - 8.0Q) < 1e-28Q);
}

TEST_F(float128_adaptive_quadrature_test_t, rejects_overflowing_total_at_its_own_range)
{
    using error_t = antiderivative_cache_error_t<scalar_t>;
    auto const integrand = [](scalar_t) { return 0.4Q * limits_t::max(); };
    auto const knots = std::array{1.0Q, 2.0Q};
    EXPECT_THAT([&] { static_cast<void>(factory(integrand, 3.0Q, 1e-28Q, knots)); },
        throws_diagnostic<error_t>(error_t{
            .reason = antiderivative_cache_error_reason_t::area_total_not_finite, .left = 2.0Q, .right = 3.0Q}));
}

// the same total is ordinary at this precision
TEST_F(float128_adaptive_quadrature_test_t, accepts_total_beyond_float64_range)
{
    auto const height = scalar_t{std::numeric_limits<float64_t>::max()};
    auto const result = factory([=](scalar_t) { return height; }, 4.0Q, 1e-28Q, std::array{1.0Q, 2.0Q});
    EXPECT_TRUE(result.antiderivative(4.0Q) == 4.0Q * height);
}

TEST_F(float128_adaptive_quadrature_test_t, rejects_coordinate_between_domain_end_and_next_float64)
{
    using error_t = antiderivative_error_t<scalar_t>;
    auto const antiderivative = factory([](scalar_t x) { return x; }, 1.0Q, 1e-28Q).antiderivative;
    auto const x = 1.0Q + 0x1p-100Q;
    EXPECT_THAT([&] { static_cast<void>(antiderivative(x)); },
        throws_diagnostic<error_t>(error_t{.reason = antiderivative_error_reason_t::coordinate_outside_domain,
            .operation = antiderivative_operation_t::integral,
            .coordinate = x}));
}

TEST_F(float128_adaptive_quadrature_test_t, cache_message_describes_segment)
{
    auto const exception = antiderivative_cache_exception_t<scalar_t>{
        {.reason = antiderivative_cache_error_reason_t::area_total_not_finite, .left = 1.5Q, .right = 2.0Q}};
    EXPECT_STREQ(
        exception.what(), "antiderivative cache construction failed: area_total_not_finite at segment [1.5, 2]");
}

TEST_F(float128_adaptive_quadrature_test_t, query_message_describes_coordinate)
{
    auto const exception
        = antiderivative_exception_t<scalar_t>{{.reason = antiderivative_error_reason_t::mean_not_finite,
            .operation = antiderivative_operation_t::mean,
            .coordinate = 2.5Q}};
    EXPECT_STREQ(exception.what(), "antiderivative mean failed: mean_not_finite at 2.5");
}

} // namespace
} // namespace crv::quadrature
