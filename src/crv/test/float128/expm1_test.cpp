// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises expm1_t at float128 precision and range
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/curves/expm1.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::model::curves {
namespace {

struct float128_curves_expm1_test_t : Test
{
    using scalar_t = float128_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    using params_t = expm1_params_t<scalar_t>;
    using sut_t = expm1_t<scalar_t>;
    using curve_t = shaping::curve_evaluator_t<sut_t>;
    using diagnostic_t = curve_t::diagnostic_t;
    using error_t = shaping::curve_evaluation_error_t;
    static_assert(is_curve<sut_t, scalar_t>);
    static_assert(is_curve<curve_t, scalar_t>);

    // With p = 1/4, the value overflows a little after the slope does. The log of the largest finite scalar is 11356.5.
    static constexpr auto p = scalar_t{0.25Q};
    static constexpr auto slope_overflow = scalar_t{2839.0Q}; // exp(11356) is finite; 4*exp(11356) is not
    static constexpr auto value_overflow = scalar_t{2850.0Q}; // exp(11400) is not finite

    // 40-digit references
    static constexpr auto e = scalar_t{2.718281828459045235360287471352662497757Q};
    static constexpr auto exp_11356 = scalar_t{7.049145799985662438461967488337849628621e4931Q};

    static auto failure(error_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason, .operation = shaping::curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    // expects relative agreement to a few units in the last place
    static auto expect_close(scalar_t actual, scalar_t expected) -> void
    {
        EXPECT_LE(fabsq(actual - expected), 4 * limits_t::epsilon() * fabsq(expected)) << actual << " vs " << expected;
    }

    curve_t const curve{sut_t::construct(params_t{.speed_scale = p}).value()};
};

TEST_F(float128_curves_expm1_test_t, origin_is_exact)
{
    EXPECT_TRUE(curve(jet_t{0.0Q, 1.0Q}) == (jet_t{0.0Q, 4.0Q}));
}

TEST_F(float128_curves_expm1_test_t, value_matches_reference)
{
    expect_close(curve(p), e - 1);
}

TEST_F(float128_curves_expm1_test_t, tangent_matches_reference)
{
    expect_close(tangent(curve(jet_t{p, -2.5Q})), -10 * e);
}

// z + z^2/2 is exactly representable here, but not in float64
TEST_F(float128_curves_expm1_test_t, preserves_second_order_term_of_small_input)
{
    auto const z = scalar_t{0x1p-100Q};
    EXPECT_EQ(curve(z * p), z + z * z / 2);
}

TEST_F(float128_curves_expm1_test_t, value_is_finite_where_slope_overflows)
{
    expect_close(curve(slope_overflow), exp_11356);
}

TEST_F(float128_curves_expm1_test_t, unit_tangent_is_rejected_where_slope_overflows)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{slope_overflow, 1.0Q})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_derivative, slope_overflow)));
}

TEST_F(float128_curves_expm1_test_t, small_tangent_is_valid_where_slope_overflows)
{
    expect_close(tangent(curve(jet_t{slope_overflow, 0.25Q})), exp_11356);
}

TEST_F(float128_curves_expm1_test_t, zero_tangent_is_valid_where_slope_overflows)
{
    EXPECT_EQ(tangent(curve(jet_t{slope_overflow, 0.0Q})), scalar_t{0});
}

// dx/p stays subnormal before it is multiplied by exp(11000), so it loses digits. The reference is exp(11000)*4/3.
TEST_F(float128_curves_expm1_test_t, large_growth_restores_subnormal_tangent)
{
    auto const sut = curve_t{sut_t::construct(params_t{.speed_scale = 0.75Q}).value()};
    auto const expected = 2.31334109237031801285123343646618912927143e4777Q * limits_t::denorm_min();
    expect_close(tangent(sut(jet_t{8250.0Q, -limits_t::denorm_min()})), -expected);
}

// 1/p is subnormal, so the unit slope has fewer digits than the result
TEST_F(float128_curves_expm1_test_t, origin_tangent_survives_subnormal_reciprocal)
{
    auto const p = ldexpq(1.5Q, limits_t::max_exponent - 1);
    auto const expected = ldexpq(scalar_t{8} / 3, 1 - limits_t::max_exponent);
    EXPECT_EQ(tangent(curve_t{sut_t::construct(params_t{.speed_scale = p}).value()}(jet_t{0.0Q, 4.0Q})), expected);
}

TEST_F(float128_curves_expm1_test_t, zero_tangent_is_valid_at_smallest_scale)
{
    auto const sut = curve_t{sut_t::construct(params_t{.speed_scale = limits_t::denorm_min()}).value()};
    EXPECT_TRUE(sut(jet_t{0.0Q, 0.0Q}) == (jet_t{0.0Q, 0.0Q}));
}

TEST_F(float128_curves_expm1_test_t, overflowing_value_is_admitted_as_positive_infinity)
{
    EXPECT_EQ(curve(value_overflow), limits_t::infinity());
}

TEST_F(float128_curves_expm1_test_t, overflowing_value_is_rejected_with_zero_tangent)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{value_overflow, 0.0Q})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::positive_infinite_primal, value_overflow)));
}

TEST_F(float128_curves_expm1_test_t, final_coordinate_is_finite_at_largest_scale)
{
    expect_close(curve_t{sut_t::construct(params_t{.speed_scale = limits_t::max()}).value()}(limits_t::max()), e - 1);
}

// The float64 tests claim specific overflows. The same inputs stay finite here, so compare them with the float64 limit.
struct float128_curves_expm1_float64_range_test_t : float128_curves_expm1_test_t
{
    static constexpr auto float64_max = static_cast<scalar_t>(std::numeric_limits<float64_t>::max());
    static constexpr auto slope_overflow = scalar_t{177.25Q};
    static constexpr auto value_overflow = scalar_t{178.0Q};
};

TEST_F(float128_curves_expm1_float64_range_test_t, value_fits_where_slope_overflows)
{
    EXPECT_LT(curve(slope_overflow), float64_max);
}

TEST_F(float128_curves_expm1_float64_range_test_t, slope_overflow_is_genuine)
{
    EXPECT_GT(tangent(curve(jet_t{slope_overflow, 1.0Q})), float64_max);
}

TEST_F(float128_curves_expm1_float64_range_test_t, value_overflow_is_genuine)
{
    EXPECT_GT(curve(value_overflow), float64_max);
}

} // namespace
} // namespace crv::model::curves
