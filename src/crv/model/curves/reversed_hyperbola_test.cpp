// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "reversed_hyperbola.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::model::curves {
namespace {

struct model_curves_reversed_hyperbola_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using input_domain_t = model::input_domain_t<scalar_t>;

    using params_t = reversed_hyperbola_t::params_t<scalar_t>;
    using evaluator_t = reversed_hyperbola_t::evaluator_t<scalar_t>;
    static_assert(is_curve<evaluator_t, scalar_t>);

    static constexpr auto inf = limits_t::infinity();
    static constexpr auto max = limits_t::max();
    static constexpr auto denorm_min = limits_t::denorm_min();

    evaluator_t const sut{params_t{.pole_speed = 8.0, .numerator = 4.0}};
};

//
// values and slopes
//
// Operands are powers of 2 unless noted, so expected results are exact.
//

struct reversed_hyperbola_jet_t
{
    char const* name;
    reversed_hyperbola_t::params_t<float_t> params;
    jet_t<float_t> input;
    jet_t<float_t> expected;
};

struct model_curves_reversed_hyperbola_jet_test_t : model_curves_reversed_hyperbola_test_t,
                                                    WithParamInterface<reversed_hyperbola_jet_t>
{
    evaluator_t const sut{GetParam().params};
};

TEST_P(model_curves_reversed_hyperbola_jet_test_t, scalar_is_exact)
{
    EXPECT_EQ(sut(primal(GetParam().input)), primal(GetParam().expected));
}

TEST_P(model_curves_reversed_hyperbola_jet_test_t, jet_is_exact)
{
    EXPECT_EQ(sut(GetParam().input), GetParam().expected);
}

reversed_hyperbola_jet_t const reversed_hyperbola_ordinary_jets[] = {
    {"origin_unit", {8.0, 4.0}, {0.0, 1.0}, {0.5, 0.0625}},
    {"origin_negative_unit", {8.0, 4.0}, {0.0, -1.0}, {0.5, -0.0625}},
    {"origin_nonunit", {8.0, 4.0}, {0.0, 1.5}, {0.5, 0.09375}},
    {"origin_zero", {8.0, 4.0}, {0.0, 0.0}, {0.5, 0.0}},
    {"half_pole_unit", {8.0, 4.0}, {4.0, 1.0}, {1.0, 0.25}},
    {"half_pole_negative_nonunit", {8.0, 4.0}, {4.0, -2.5}, {1.0, -0.625}},
    {"unit_distance", {8.0, 4.0}, {7.0, 1.0}, {4.0, 4.0}},
    {"near_pole_unit", {8.0, 4.0}, {7.5, 1.0}, {8.0, 16.0}},
    {"near_pole_negative_nonunit", {8.0, 4.0}, {7.5, -2.5}, {8.0, -40.0}},
    {"near_pole_large_tangent", {8.0, 4.0}, {7.5, 64.0}, {8.0, 1024.0}},
    {"near_pole_zero", {8.0, 4.0}, {7.5, 0.0}, {8.0, 0.0}},
};
INSTANTIATE_TEST_SUITE_P(ordinary, model_curves_reversed_hyperbola_jet_test_t,
    ValuesIn(reversed_hyperbola_ordinary_jets), test_name_generator_t<reversed_hyperbola_jet_t>{});

// 2^(max_exponent*numerator/16)
auto scaled_exp2(int numerator) -> float_t
{
    return std::ldexp(1.0, std::numeric_limits<float_t>::max_exponent / 16 * numerator);
}

// Each result is representable, but the named intermediate is not. Exponents are sixteenths of max_exponent.
reversed_hyperbola_jet_t const reversed_hyperbola_extreme_jets[] = {
    {"squared_distance_overflows", {scaled_exp2(10), scaled_exp2(15)}, {0.0, 1.0}, {scaled_exp2(5), scaled_exp2(-5)}},
    {"squared_distance_underflows", {scaled_exp2(-10), scaled_exp2(-15)}, {0.0, 1.0},
        {scaled_exp2(-5), scaled_exp2(5)}},
    {"unit_slope_overflows", {scaled_exp2(-10), 1.0}, {0.0, scaled_exp2(-10)}, {scaled_exp2(10), scaled_exp2(10)}},
    {"unit_slope_underflows", {scaled_exp2(10), 1.0}, {0.0, scaled_exp2(10)}, {scaled_exp2(-10), scaled_exp2(-10)}},
    {"negative_unit_slope_underflows", {scaled_exp2(10), 1.0}, {0.0, -scaled_exp2(10)},
        {scaled_exp2(-10), -scaled_exp2(-10)}},
    {"tangent_quotient_overflows", {scaled_exp2(-10), scaled_exp2(-15)}, {0.0, scaled_exp2(8)},
        {scaled_exp2(-5), scaled_exp2(13)}},
    {"negative_tangent_quotient_overflows", {scaled_exp2(-10), scaled_exp2(-15)}, {0.0, -scaled_exp2(8)},
        {scaled_exp2(-5), -scaled_exp2(13)}},
    {"tangent_quotient_underflows", {scaled_exp2(10), scaled_exp2(15)}, {0.0, scaled_exp2(-8)},
        {scaled_exp2(5), scaled_exp2(-13)}},
    {"tangent_product_overflows", {scaled_exp2(5), scaled_exp2(15)}, {0.0, scaled_exp2(8)},
        {scaled_exp2(10), scaled_exp2(13)}},
    {"tangent_product_underflows", {scaled_exp2(-5), scaled_exp2(-15)}, {0.0, scaled_exp2(-8)},
        {scaled_exp2(-10), scaled_exp2(-13)}},
};
INSTANTIATE_TEST_SUITE_P(extreme, model_curves_reversed_hyperbola_jet_test_t, ValuesIn(reversed_hyperbola_extreme_jets),
    test_name_generator_t<reversed_hyperbola_jet_t>{});

TEST_F(model_curves_reversed_hyperbola_test_t, decimal_slope_survives_overflowing_squared_distance)
{
    auto const large = evaluator_t{params_t{.pole_speed = 1e200, .numerator = 1e300}};
    EXPECT_DOUBLE_EQ(tangent(large(jet_t{0.0, 1.0})), 1e-100);
}

TEST_F(model_curves_reversed_hyperbola_test_t, decimal_slope_survives_underflowing_squared_distance)
{
    auto const small = evaluator_t{params_t{.pole_speed = 1e-200, .numerator = 1e-300}};
    EXPECT_DOUBLE_EQ(tangent(small(jet_t{0.0, 1.0})), 1e100);
}

TEST_F(model_curves_reversed_hyperbola_test_t, increases_toward_pole)
{
    EXPECT_LT(sut(2.0), sut(6.0));
}

TEST_F(model_curves_reversed_hyperbola_test_t, has_no_interior_critical_points)
{
    EXPECT_TRUE(sut.critical_points().empty());
}

//
// domain geometry
//

struct model_curves_reversed_hyperbola_domain_test_t : model_curves_reversed_hyperbola_test_t,
                                                       WithParamInterface<float_t>
{
    scalar_t pole = GetParam();
    input_domain_t domain = evaluator_t{params_t{.pole_speed = pole, .numerator = 1.0}}.input_domain();
};

TEST_P(model_curves_reversed_hyperbola_domain_test_t, starts_at_origin)
{
    EXPECT_EQ(domain.first(), scalar_t{0});
}

TEST_P(model_curves_reversed_hyperbola_domain_test_t, ends_below_pole)
{
    EXPECT_LT(domain.last(), pole);
}

// nothing representable lies between the last input and the pole
TEST_P(model_curves_reversed_hyperbola_domain_test_t, ends_adjacent_to_pole)
{
    EXPECT_EQ(std::nextafter(domain.last(), inf), pole);
}

INSTANTIATE_TEST_SUITE_P(poles, model_curves_reversed_hyperbola_domain_test_t,
    Values(model_curves_reversed_hyperbola_test_t::denorm_min, std::numeric_limits<float_t>::min(), 1.0, 2.5,
        model_curves_reversed_hyperbola_test_t::max));

TEST_F(model_curves_reversed_hyperbola_test_t, smallest_pole_has_singleton_domain)
{
    auto const smallest = evaluator_t{params_t{.pole_speed = denorm_min, .numerator = 1.0}};
    EXPECT_EQ(smallest.input_domain(), (input_domain_t{0.0, 0.0}));
}

//
// checked evaluation
//

struct model_curves_reversed_hyperbola_integration_test_t : model_curves_reversed_hyperbola_test_t
{
    using curve_t = shaping::curve_evaluator_t<evaluator_t>;
    using diagnostic_t = curve_t::diagnostic_t;
    using error_t = shaping::curve_evaluation_error_t;
    static_assert(is_curve<curve_t, scalar_t>);

    static constexpr auto pole = scalar_t{1};
    static constexpr auto slope_overflow = scalar_t{0.75}; // value is max/2, slope is 2*max
    static constexpr auto value_overflow = scalar_t{0.9375}; // value is 2*max

    static auto failure(error_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason, .operation = shaping::curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    static auto make_curve(scalar_t pole_speed, scalar_t numerator) -> curve_t
    {
        return curve_t{evaluator_t{params_t{.pole_speed = pole_speed, .numerator = numerator}}};
    }

    scalar_t const last = std::nextafter(pole, scalar_t{0});
    curve_t const ordinary = make_curve(pole, 1.0);
    curve_t const overflowing = make_curve(pole, max / 8);
};

TEST_F(model_curves_reversed_hyperbola_integration_test_t, admits_origin)
{
    EXPECT_EQ(ordinary(jet_t{0.0, 1.0}), (jet_t{1.0, 1.0}));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, admits_interior_coordinate)
{
    EXPECT_EQ(ordinary(jet_t{0.5, 1.0}), (jet_t{2.0, 4.0}));
}

// the last distance is epsilon/2
TEST_F(model_curves_reversed_hyperbola_integration_test_t, last_coordinate_is_finite_for_ordinary_numerator)
{
    auto const y = 2 / limits_t::epsilon();
    EXPECT_EQ(ordinary(jet_t{last, 1.0}), (jet_t{y, y * y}));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, last_coordinate_is_admitted_when_value_overflows)
{
    EXPECT_EQ(overflowing(last), inf);
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, value_is_finite_where_slope_overflows)
{
    EXPECT_EQ(overflowing(slope_overflow), max / 2);
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, overflowing_value_is_admitted_as_positive_infinity)
{
    EXPECT_EQ(overflowing(value_overflow), inf);
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, zero_tangent_is_valid_where_slope_overflows)
{
    EXPECT_EQ(overflowing(jet_t{slope_overflow, 0.0}), (jet_t{max / 2, 0.0}));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, small_tangent_is_valid_where_slope_overflows)
{
    EXPECT_EQ(overflowing(jet_t{slope_overflow, 0.25}), (jet_t{max / 2, max / 2}));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, singleton_domain_admits_its_only_coordinate)
{
    EXPECT_EQ(make_curve(denorm_min, denorm_min)(jet_t{0.0, denorm_min}), (jet_t{1.0, 1.0}));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, singleton_domain_rejects_its_pole)
{
    auto const singleton = make_curve(denorm_min, denorm_min);
    EXPECT_THAT([&] { static_cast<void>(singleton(denorm_min)); },
        throws_diagnostic<diagnostic_t>(failure(error_t::input_outside_domain, denorm_min)));
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, largest_pole_admits_last_coordinate)
{
    auto const x = std::nextafter(max, scalar_t{0});
    EXPECT_EQ(make_curve(max, max - x)(x), scalar_t{1});
}

TEST_F(model_curves_reversed_hyperbola_integration_test_t, largest_pole_is_rejected)
{
    auto const largest = make_curve(max, 1.0);
    EXPECT_THAT([&] { static_cast<void>(largest(max)); },
        throws_diagnostic<diagnostic_t>(failure(error_t::input_outside_domain, max)));
}

struct model_curves_reversed_hyperbola_finite_tangent_test_t : model_curves_reversed_hyperbola_integration_test_t,
                                                               WithParamInterface<float_t>
{};

TEST_P(model_curves_reversed_hyperbola_finite_tangent_test_t, overflowing_value_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(overflowing(jet_t{value_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::positive_infinite_primal, value_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_reversed_hyperbola_finite_tangent_test_t, Values(1.0, -1.0, 0.0));

struct model_curves_reversed_hyperbola_unit_tangent_test_t : model_curves_reversed_hyperbola_integration_test_t,
                                                             WithParamInterface<float_t>
{};

TEST_P(model_curves_reversed_hyperbola_unit_tangent_test_t, overflowing_slope_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(overflowing(jet_t{slope_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_derivative, slope_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_reversed_hyperbola_unit_tangent_test_t, Values(1.0, -1.0));

struct model_curves_reversed_hyperbola_nonfinite_tangent_test_t : model_curves_reversed_hyperbola_integration_test_t,
                                                                  WithParamInterface<float_t>
{};

// evaluating first would report positive_infinite_primal
TEST_P(model_curves_reversed_hyperbola_nonfinite_tangent_test_t, is_rejected_before_overflowing_value)
{
    EXPECT_THAT([&] { static_cast<void>(overflowing(jet_t{value_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_input_tangent, value_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_reversed_hyperbola_nonfinite_tangent_test_t,
    Values(model_curves_reversed_hyperbola_test_t::inf, -model_curves_reversed_hyperbola_test_t::inf,
        std::numeric_limits<float_t>::quiet_NaN()));

struct model_curves_reversed_hyperbola_outside_domain_test_t : model_curves_reversed_hyperbola_integration_test_t,
                                                               WithParamInterface<float_t>
{
    static auto is_domain_failure() -> Matcher<diagnostic_t const&>
    {
        return Field(&diagnostic_t::reason, error_t::input_outside_domain);
    }
};

TEST_P(model_curves_reversed_hyperbola_outside_domain_test_t, scalar_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(ordinary(GetParam())); }, throws_diagnostic<diagnostic_t>(is_domain_failure()));
}

TEST_P(model_curves_reversed_hyperbola_outside_domain_test_t, jet_with_zero_tangent_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(ordinary(jet_t{GetParam(), 0.0})); },
        throws_diagnostic<diagnostic_t>(is_domain_failure()));
}

// pole, its successor, and the right branch, then inputs invalid for any pole
INSTANTIATE_TEST_SUITE_P(inputs, model_curves_reversed_hyperbola_outside_domain_test_t,
    Values(1.0, std::nextafter(1.0, 2.0), 2.0, -model_curves_reversed_hyperbola_test_t::denorm_min,
        model_curves_reversed_hyperbola_test_t::inf, -model_curves_reversed_hyperbola_test_t::inf,
        std::numeric_limits<float_t>::quiet_NaN()));

//
// construction preconditions
//
// These are debug assertions. Release builds do not check them.
//

struct model_curves_reversed_hyperbola_valid_params_test_t : model_curves_reversed_hyperbola_test_t,
                                                             WithParamInterface<float_t>
{};

// f(0) = c/a
TEST_P(model_curves_reversed_hyperbola_valid_params_test_t, are_accepted)
{
    EXPECT_EQ((evaluator_t{params_t{.pole_speed = GetParam(), .numerator = GetParam()}}(scalar_t{0})), scalar_t{1});
}

INSTANTIATE_TEST_SUITE_P(boundaries, model_curves_reversed_hyperbola_valid_params_test_t,
    Values(model_curves_reversed_hyperbola_test_t::denorm_min, model_curves_reversed_hyperbola_test_t::max));

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

struct model_curves_reversed_hyperbola_invalid_param_test_t : model_curves_reversed_hyperbola_test_t,
                                                              WithParamInterface<float_t>
{};

TEST_P(model_curves_reversed_hyperbola_invalid_param_test_t, pole_speed_asserts)
{
    EXPECT_DEATH((evaluator_t{params_t{.pole_speed = GetParam(), .numerator = 1.0}}), "a must be finite and positive");
}

TEST_P(model_curves_reversed_hyperbola_invalid_param_test_t, numerator_asserts)
{
    EXPECT_DEATH((evaluator_t{params_t{.pole_speed = 1.0, .numerator = GetParam()}}), "c must be finite and positive");
}

INSTANTIATE_TEST_SUITE_P(params, model_curves_reversed_hyperbola_invalid_param_test_t,
    Values(0.0, -model_curves_reversed_hyperbola_test_t::denorm_min, model_curves_reversed_hyperbola_test_t::inf,
        -model_curves_reversed_hyperbola_test_t::inf, std::numeric_limits<float_t>::quiet_NaN()));

TEST_F(model_curves_reversed_hyperbola_test_t, negative_input_asserts)
{
    EXPECT_DEATH(static_cast<void>(sut(-denorm_min)), "input must be nonnegative");
}

TEST_F(model_curves_reversed_hyperbola_test_t, pole_input_asserts)
{
    EXPECT_DEATH(static_cast<void>(sut(8.0)), "input must be below the pole");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::model::curves
