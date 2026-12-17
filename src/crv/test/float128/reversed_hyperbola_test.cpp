// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises reversed_hyperbola_t at float128 precision and range
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/curves/reversed_hyperbola.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::model::curves {
namespace {

struct float128_curves_reversed_hyperbola_test_t : Test
{
    using scalar_t = float128_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    using params_t = reversed_hyperbola_t::params_t<scalar_t>;
    using evaluator_t = reversed_hyperbola_t::evaluator_t<scalar_t>;
    using curve_t = shaping::curve_evaluator_t<evaluator_t>;
    using diagnostic_t = curve_t::diagnostic_t;
    using error_t = shaping::curve_evaluation_error_t;
    static_assert(is_curve<evaluator_t, scalar_t>);
    static_assert(is_curve<curve_t, scalar_t>);

    static constexpr auto max = limits_t::max();
    static constexpr auto denorm_min = limits_t::denorm_min();

    static constexpr auto pole = scalar_t{1.0Q};
    static constexpr auto slope_overflow = scalar_t{0.75Q}; // value is max/2, slope is 2*max
    static constexpr auto value_overflow = scalar_t{0.9375Q}; // value is 2*max

    static auto failure(error_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason, .operation = shaping::curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    static auto make_curve(scalar_t pole_speed, scalar_t numerator) -> curve_t
    {
        return curve_t{evaluator_t{params_t{.pole_speed = pole_speed, .numerator = numerator}}};
    }

    // 2^(max_exponent*numerator/16)
    static auto scaled_exp2(int numerator) -> scalar_t { return ldexpq(1.0Q, limits_t::max_exponent / 16 * numerator); }

    curve_t const ordinary = make_curve(pole, 1.0Q);
    curve_t const overflowing = make_curve(pole, max / 8);
};

TEST_F(float128_curves_reversed_hyperbola_test_t, interior_jet_is_exact)
{
    EXPECT_TRUE(ordinary(jet_t{0.5Q, -2.5Q}) == (jet_t{2.0Q, -10.0Q}));
}

// the last distance is epsilon/2, which float64 cannot resolve next to 1
TEST_F(float128_curves_reversed_hyperbola_test_t, last_coordinate_is_finite_for_ordinary_numerator)
{
    auto const y = 2 / limits_t::epsilon();
    EXPECT_TRUE(ordinary(jet_t{ordinary.input_domain().last(), 1.0Q}) == (jet_t{y, y * y}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, last_coordinate_is_adjacent_to_pole)
{
    EXPECT_EQ(std::nextafter(ordinary.input_domain().last(), limits_t::infinity()), pole);
}

TEST_F(float128_curves_reversed_hyperbola_test_t, last_coordinate_is_admitted_when_value_overflows)
{
    EXPECT_EQ(overflowing(overflowing.input_domain().last()), limits_t::infinity());
}

TEST_F(float128_curves_reversed_hyperbola_test_t, pole_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(ordinary(pole)); },
        throws_diagnostic<diagnostic_t>(failure(error_t::input_outside_domain, pole)));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, pole_successor_is_rejected)
{
    auto const successor = std::nextafter(pole, limits_t::infinity());
    EXPECT_THAT([&] { static_cast<void>(ordinary(successor)); },
        throws_diagnostic<diagnostic_t>(failure(error_t::input_outside_domain, successor)));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, smallest_pole_admits_only_origin)
{
    auto const singleton = make_curve(denorm_min, denorm_min);
    EXPECT_TRUE(singleton(jet_t{0.0Q, denorm_min}) == (jet_t{1.0Q, 1.0Q}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, smallest_pole_is_rejected)
{
    auto const singleton = make_curve(denorm_min, denorm_min);
    EXPECT_THAT([&] { static_cast<void>(singleton(denorm_min)); },
        throws_diagnostic<diagnostic_t>(failure(error_t::input_outside_domain, denorm_min)));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, largest_pole_admits_last_coordinate)
{
    auto const x = std::nextafter(max, scalar_t{0});
    EXPECT_EQ(make_curve(max, max - x)(x), scalar_t{1});
}

TEST_F(float128_curves_reversed_hyperbola_test_t, slope_survives_overflowing_squared_distance)
{
    auto const large = make_curve(scaled_exp2(10), scaled_exp2(15));
    EXPECT_TRUE(large(jet_t{0.0Q, 1.0Q}) == (jet_t{scaled_exp2(5), scaled_exp2(-5)}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, slope_survives_underflowing_squared_distance)
{
    auto const small = make_curve(scaled_exp2(-10), scaled_exp2(-15));
    EXPECT_TRUE(small(jet_t{0.0Q, 1.0Q}) == (jet_t{scaled_exp2(-5), scaled_exp2(5)}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, large_tangent_survives_small_distance)
{
    auto const small = make_curve(scaled_exp2(-10), scaled_exp2(-15));
    EXPECT_TRUE(small(jet_t{0.0Q, scaled_exp2(8)}) == (jet_t{scaled_exp2(-5), scaled_exp2(13)}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, tangent_survives_value_that_underflows_to_zero)
{
    auto const sut = make_curve(scaled_exp2(10), scaled_exp2(-10));
    EXPECT_TRUE(sut(jet_t{0.0Q, -scaled_exp2(15)}) == (jet_t{0.0Q, -scaled_exp2(-15)}));
}

// 1 + epsilon marks digits that the subnormal value cannot hold
TEST_F(float128_curves_reversed_hyperbola_test_t, tangent_keeps_digits_lost_by_subnormal_value)
{
    auto const marked = 1 + limits_t::epsilon();
    auto const sut = make_curve(ldexpq(1.0Q, 10000), ldexpq(marked, -6480));
    EXPECT_TRUE(sut(jet_t{0.0Q, ldexpq(1.0Q, 16000)}) == (jet_t{ldexpq(1.0Q, -16480), ldexpq(marked, -10480)}));
}

// the distance and numerator are subnormal, and both the value and the input tangent are below 1
TEST_F(float128_curves_reversed_hyperbola_test_t, tangent_survives_subnormal_distance)
{
    auto const sut = make_curve(ldexpq(1.0Q, -16480), denorm_min);
    EXPECT_TRUE(sut(jet_t{0.0Q, ldexpq(1.0Q, -90)}) == (jet_t{ldexpq(1.0Q, -14), ldexpq(1.0Q, 16376)}));
}

// the exact tangent is 2^-16494/(9/4*2^-82)
TEST_F(float128_curves_reversed_hyperbola_test_t, tangent_keeps_digits_with_subnormal_numerator)
{
    auto const actual = tangent(make_curve(ldexpq(1.5Q, -41), denorm_min)(jet_t{0.0Q, 1.0Q}));
    auto const expected = ldexpq(scalar_t{4} / 9, -16494 + 82);
    EXPECT_LE(fabsq(actual - expected), 4 * limits_t::epsilon() * expected) << actual << " vs " << expected;
}

// the exact tangent is 2^300*2^-16494/(9/16)
TEST_F(float128_curves_reversed_hyperbola_test_t, tangent_keeps_digits_with_subnormal_input_tangent)
{
    auto const actual = tangent(make_curve(0.75Q, ldexpq(1.0Q, 300))(jet_t{0.0Q, denorm_min}));
    auto const expected = ldexpq(scalar_t{16} / 9, -16494 + 300);
    EXPECT_LE(fabsq(actual - expected), 4 * limits_t::epsilon() * expected) << actual << " vs " << expected;
}

TEST_F(float128_curves_reversed_hyperbola_test_t, small_tangent_is_valid_where_slope_overflows)
{
    EXPECT_TRUE(overflowing(jet_t{slope_overflow, 0.25Q}) == (jet_t{max / 2, max / 2}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, zero_tangent_is_valid_where_slope_overflows)
{
    EXPECT_TRUE(overflowing(jet_t{slope_overflow, 0.0Q}) == (jet_t{max / 2, 0.0Q}));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, unit_tangent_is_rejected_where_slope_overflows)
{
    EXPECT_THAT([&] { static_cast<void>(overflowing(jet_t{slope_overflow, 1.0Q})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_derivative, slope_overflow)));
}

TEST_F(float128_curves_reversed_hyperbola_test_t, overflowing_value_is_admitted_as_positive_infinity)
{
    EXPECT_EQ(overflowing(value_overflow), limits_t::infinity());
}

TEST_F(float128_curves_reversed_hyperbola_test_t, overflowing_value_is_rejected_with_zero_tangent)
{
    EXPECT_THAT([&] { static_cast<void>(overflowing(jet_t{value_overflow, 0.0Q})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::positive_infinite_primal, value_overflow)));
}

// The float64 tests claim specific overflows. The same parameters stay finite here, so the results are exact.
struct float128_curves_reversed_hyperbola_float64_range_test_t : float128_curves_reversed_hyperbola_test_t
{
    static constexpr auto float64_max = static_cast<scalar_t>(std::numeric_limits<float64_t>::max());
    curve_t const curve = make_curve(pole, float64_max / 8);
};

TEST_F(float128_curves_reversed_hyperbola_float64_range_test_t, slope_overflow_is_genuine)
{
    EXPECT_TRUE(curve(jet_t{slope_overflow, 1.0Q}) == (jet_t{float64_max / 2, float64_max * 2}));
}

TEST_F(float128_curves_reversed_hyperbola_float64_range_test_t, value_overflow_is_genuine)
{
    EXPECT_EQ(curve(value_overflow), float64_max * 2);
}

} // namespace
} // namespace crv::model::curves
