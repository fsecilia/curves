// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises spline targets beyond the range of crv::float_t
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

struct float128_curve_target_test_t : Test
{
    using scalar_t = float128_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using error_t = curve_target_error_t<scalar_t>;

    struct constant_curve_t
    {
        scalar_t gain;

        auto operator()(scalar_t) const -> scalar_t { return gain; }
        auto operator()(jet_t) const -> jet_t { return {gain, 0.0Q}; }
    };

    struct constant_antiderivative_t
    {
        using scalar_t = float128_t;

        scalar_t gain;

        auto mean_integrand(scalar_t) const -> scalar_t { return gain; }
        auto derivative(scalar_t) const -> scalar_t { return gain; }
    };
};

// the same product overflows float64
TEST_F(float128_curve_target_test_t, gain_transfer_accepts_product_beyond_float64_range)
{
    auto const gain = scalar_t{std::numeric_limits<float64_t>::max()};
    auto const target = gain_curve_target_t{constant_curve_t{gain}};
    EXPECT_TRUE(sample_transfer(target, jet_t{256.0Q, 1.0Q}).y == (jet_t{256.0Q * gain, gain}));
}

TEST_F(float128_curve_target_test_t, gain_transfer_rejects_overflow_at_its_own_range)
{
    auto const target = gain_curve_target_t{constant_curve_t{limits_t::max() / 2.0Q}};
    EXPECT_THAT([&] { static_cast<void>(target.transfer(jet_t{256.0Q, 1.0Q})); },
        throws_diagnostic<error_t>(error_t{.reason = curve_target_error_reason_t::primal_not_finite,
            .operation = curve_target_operation_t::transfer_jet,
            .coordinate = 256.0Q}));
}

TEST_F(float128_curve_target_test_t, gain_rejects_its_own_infinity)
{
    auto const target = gain_curve_target_t{constant_curve_t{limits_t::infinity()}};
    EXPECT_THAT([&] { static_cast<void>(target.gain(scalar_t{2.0Q})); },
        throws_diagnostic<error_t>(error_t{.reason = curve_target_error_reason_t::primal_not_finite,
            .operation = curve_target_operation_t::gain,
            .coordinate = 2.0Q}));
}

TEST_F(float128_curve_target_test_t, sensitivity_transfer_rejects_overflow_at_its_own_range)
{
    auto const target = sensitivity_curve_target_t{constant_antiderivative_t{limits_t::max() / 2.0Q}};
    EXPECT_THAT([&] { static_cast<void>(target.transfer(jet_t{1.0Q, 4.0Q})); },
        throws_diagnostic<error_t>(error_t{.reason = curve_target_error_reason_t::tangent_not_finite,
            .operation = curve_target_operation_t::transfer_jet,
            .coordinate = 1.0Q}));
}

TEST_F(float128_curve_target_test_t, message_describes_coordinate)
{
    auto const exception = curve_target_exception_t<scalar_t>{{.reason = curve_target_error_reason_t::primal_not_finite,
        .operation = curve_target_operation_t::transfer,
        .coordinate = 2.5Q}};
    EXPECT_STREQ(exception.what(), "curve target transfer failed: primal_not_finite at 2.5");
}

} // namespace
} // namespace crv::spline
