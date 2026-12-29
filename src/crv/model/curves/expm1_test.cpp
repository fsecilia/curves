// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "expm1.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::model::curves {
namespace {

struct model_curves_expm1_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using input_domain_t = model::input_domain_t<scalar_t>;

    using params_t = expm1_params_t<scalar_t>;
    using sut_t = expm1_t<scalar_t>;
    static_assert(is_curve<sut_t, scalar_t>);

    static constexpr auto inf = limits_t::infinity();
    static constexpr auto max = limits_t::max();
    static constexpr auto denorm_min = limits_t::denorm_min();

    // e, rounded from a 40-digit reference
    static constexpr auto e = scalar_t{2.718281828459045235360287471352662497757};

    static constexpr auto p = scalar_t{4};

    sut_t const sut = sut_t::construct(params_t{.speed_scale = p}).value();
};

//
// scalar
//

TEST_F(model_curves_expm1_test_t, origin_is_exactly_zero)
{
    EXPECT_EQ(sut(scalar_t{0}), scalar_t{0});
}

struct expm1_value_t
{
    char const* name;
    float_t input;
    float_t expected;
};

struct model_curves_expm1_value_test_t : model_curves_expm1_test_t, WithParamInterface<expm1_value_t>
{};

TEST_P(model_curves_expm1_value_test_t, matches_reference)
{
    EXPECT_DOUBLE_EQ(sut(GetParam().input), GetParam().expected);
}

// 40-digit references for expm1(input/4)
expm1_value_t const expm1_values[] = {
    {"below_scale", 2.0, 0.6487212707001281468486507878141635716538},
    {"at_scale", 4.0, 1.718281828459045235360287471352662497757},
    {"above_scale", 8.0, 6.38905609893065022723042746057500781318},
};
INSTANTIATE_TEST_SUITE_P(
    cases, model_curves_expm1_value_test_t, ValuesIn(expm1_values), test_name_generator_t<expm1_value_t>{});

TEST_F(model_curves_expm1_test_t, increases_away_from_origin)
{
    EXPECT_LT(sut(p / 2), sut(p * 2));
}

// exp(z) - 1 evaluates to zero here
TEST_F(model_curves_expm1_test_t, preserves_input_below_unit_precision)
{
    auto const input = limits_t::epsilon() / 256;
    EXPECT_EQ(sut_t::construct(params_t{.speed_scale = 1.0}).value()(input), input);
}

// z + z^2/2 is exactly representable here, and the next term is below half an ulp. exp(z) - 1 loses the second term.
TEST_F(model_curves_expm1_test_t, preserves_second_order_term_of_small_input)
{
    auto const z = std::ldexp(scalar_t{1}, -(limits_t::digits / 2 + 4));
    EXPECT_EQ(sut_t::construct(params_t{.speed_scale = 1.0}).value()(z), z + z * z / 2);
}

TEST_F(model_curves_expm1_test_t, preserves_smallest_positive_input)
{
    auto const input = limits_t::denorm_min();
    EXPECT_EQ(sut_t::construct(params_t{.speed_scale = 1.0}).value()(input), input);
}

TEST_F(model_curves_expm1_test_t, final_coordinate_overflows_at_ordinary_scale)
{
    EXPECT_EQ(sut(max), inf);
}

TEST_F(model_curves_expm1_test_t, final_coordinate_is_finite_at_largest_scale)
{
    EXPECT_DOUBLE_EQ(sut_t::construct(params_t{.speed_scale = max}).value()(max), e - 1);
}

//
// jet
//

struct expm1_jet_t
{
    char const* name;
    float_t speed_scale;
    jet_t<float_t> input;
    float_t expected_tangent;
};

struct model_curves_expm1_tangent_test_t : model_curves_expm1_test_t, WithParamInterface<expm1_jet_t>
{
    sut_t const sut = sut_t::construct(params_t{.speed_scale = GetParam().speed_scale}).value();
};

TEST_P(model_curves_expm1_tangent_test_t, primal_matches_scalar)
{
    EXPECT_EQ(primal(sut(GetParam().input)), sut(primal(GetParam().input)));
}

TEST_P(model_curves_expm1_tangent_test_t, checked_evaluator_admits_jet)
{
    EXPECT_EQ(shaping::curve_evaluator_t{sut}(GetParam().input), sut(GetParam().input));
}

TEST_P(model_curves_expm1_tangent_test_t, tangent_matches_reference)
{
    EXPECT_DOUBLE_EQ(tangent(sut(GetParam().input)), GetParam().expected_tangent);
}

constexpr auto expm1_e = model_curves_expm1_test_t::e;
expm1_jet_t const expm1_ordinary_jets[] = {
    {"origin_unit", 4.0, {0.0, 1.0}, 0.25},
    {"origin_negative_unit", 4.0, {0.0, -1.0}, -0.25},
    {"origin_nonunit", 4.0, {0.0, 1.5}, 0.375},
    {"origin_small_scale", 0.25, {0.0, 1.5}, 6.0},
    {"scale_unit", 4.0, {4.0, 1.0}, expm1_e / 4},
    {"scale_negative_nonunit", 4.0, {4.0, -2.5}, -expm1_e * 0.625},
    {"unit_scale", 1.0, {1.0, 1.0}, expm1_e},
    {"small_scale_unit", 0.25, {0.25, 1.0}, expm1_e * 4},
    {"small_scale_negative_nonunit", 0.25, {0.25, -2.5}, -expm1_e * 10},
};
INSTANTIATE_TEST_SUITE_P(
    ordinary, model_curves_expm1_tangent_test_t, ValuesIn(expm1_ordinary_jets), test_name_generator_t<expm1_jet_t>{});

// each result is representable, but a different order of multiplication and division leaves the range
constexpr auto expm1_max_exponent = std::numeric_limits<float_t>::max_exponent;
expm1_jet_t const expm1_extreme_jets[] = {
    // exp(709)*4 overflows; exp(709) does not
    {"small_tangent_restores_overflowing_slope", 0.25, {177.25, 0.25}, 8.218407461554972189241372386597816393245e307},

    // the slope alone is 2^(max_exponent + 16)
    {"small_tangent_restores_overflowing_origin_slope", std::ldexp(1.0, -expm1_max_exponent - 16),
        {0.0, std::ldexp(1.0, -expm1_max_exponent - 16)}, 1.0},

    // dx*exp(1) overflows before it is divided by p
    {"large_scale_restores_overflowing_product", std::ldexp(1.0, 16),
        {std::ldexp(1.0, 16), std::ldexp(1.0, expm1_max_exponent - 1)},
        std::ldexp(expm1_e, expm1_max_exponent - 1 - 16)},

    // dx/p underflows before it is multiplied by exp(512)
    {"large_growth_restores_underflowing_quotient", std::ldexp(1.0, expm1_max_exponent / 2),
        {std::ldexp(1.0, expm1_max_exponent / 2 + 9), std::ldexp(1.0, -expm1_max_exponent * 5 / 8)},
        std::ldexp(2.284413586539756640378751517122403422897e222, -expm1_max_exponent * 9 / 8)},

    // dx/p stays subnormal before it is multiplied by exp(600), so it loses digits
    {"large_growth_restores_subnormal_tangent", 0.75, {450.0, model_curves_expm1_test_t::denorm_min},
        2.485492949001446810567151598797709425958e-63},
    {"large_growth_restores_negative_subnormal_tangent", 0.75, {450.0, -model_curves_expm1_test_t::denorm_min},
        -2.485492949001446810567151598797709425958e-63},

    {"all_operands_smallest", model_curves_expm1_test_t::denorm_min,
        {model_curves_expm1_test_t::denorm_min, model_curves_expm1_test_t::denorm_min}, expm1_e},
    {"all_operands_largest", model_curves_expm1_test_t::max,
        {model_curves_expm1_test_t::max, model_curves_expm1_test_t::max}, expm1_e},
};
INSTANTIATE_TEST_SUITE_P(
    extreme, model_curves_expm1_tangent_test_t, ValuesIn(expm1_extreme_jets), test_name_generator_t<expm1_jet_t>{});

// The growth factor is exactly 1 at the origin, so the tangent is dx/p rounded once.
struct model_curves_expm1_origin_tangent_test_t : model_curves_expm1_test_t, WithParamInterface<expm1_jet_t>
{
    sut_t const sut = sut_t::construct(params_t{.speed_scale = GetParam().speed_scale}).value();
};

TEST_P(model_curves_expm1_origin_tangent_test_t, checked_jet_is_exact)
{
    EXPECT_EQ(shaping::curve_evaluator_t{sut}(GetParam().input), (jet_t{0.0, GetParam().expected_tangent}));
}

expm1_jet_t const expm1_origin_jets[] = {
    // 1/p is subnormal, so the unit slope has fewer digits than the result. References have 40 digits.
    {"subnormal_reciprocal", 0x1.5555555555555p1023, {0.0, 4.0}, 3.337610787760802259909966266466070447349e-308},
    {"subnormal_reciprocal_worst_rounding", 0x1.d5f4b3ac79505p+1023, {0.0, 4.0},
        2.424137874454688232523522193983455735183e-308},

    {"subnormal_scale", 0x3p-1074, {0.0, 0x3p-1074}, 1.0},
    {"unit_slope_overflows_with_zero_tangent", 0x3p-1074, {0.0, 0.0}, 0.0},
    {"result_is_largest_finite", 0.25, {0.0, model_curves_expm1_test_t::max / 4}, model_curves_expm1_test_t::max},
    {"result_is_subnormal", 0x1p1000, {0.0, 0x3p-74}, 0x3p-1074},
    {"result_is_smallest_negative", 0x1p1000, {0.0, -0x1p-74}, -0x1p-1074},
    {"result_rounds_to_zero", 0x1p1000, {0.0, 0x1p-76}, 0.0},
};
INSTANTIATE_TEST_SUITE_P(
    cases, model_curves_expm1_origin_tangent_test_t, ValuesIn(expm1_origin_jets), test_name_generator_t<expm1_jet_t>{});

TEST_F(model_curves_expm1_test_t, zero_tangent_is_exactly_zero)
{
    EXPECT_EQ(tangent(sut(jet_t{p, 0.0})), scalar_t{0});
}

//
// geometry
//

TEST_F(model_curves_expm1_test_t, input_domain_is_all_nonnegative_finite_inputs)
{
    EXPECT_EQ(sut.input_domain(), (input_domain_t{0.0, max}));
}

TEST_F(model_curves_expm1_test_t, has_no_interior_critical_points)
{
    EXPECT_TRUE(sut.critical_points().empty());
}

//
// checked evaluation
//

struct model_curves_expm1_integration_test_t : model_curves_expm1_test_t
{
    using curve_t = shaping::curve_evaluator_t<sut_t>;
    using diagnostic_t = curve_t::diagnostic_t;
    using error_t = shaping::curve_evaluation_error_t;
    static_assert(is_curve<curve_t, scalar_t>);

    // With p = 1/4, the value overflows a little after the slope does.
    static constexpr auto p = scalar_t{0.25};
    static constexpr auto slope_overflow = scalar_t{177.25}; // exp(709) is finite; 4*exp(709) is not
    static constexpr auto value_overflow = scalar_t{178}; // exp(712) is not finite

    static auto failure(error_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason, .operation = shaping::curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    curve_t const curve{sut_t::construct(params_t{.speed_scale = p}).value()};
};

TEST_F(model_curves_expm1_integration_test_t, admits_origin)
{
    EXPECT_EQ(curve(jet_t{0.0, 1.0}), (jet_t{0.0, 4.0}));
}

TEST_F(model_curves_expm1_integration_test_t, value_is_finite_where_slope_overflows)
{
    EXPECT_DOUBLE_EQ(curve(slope_overflow), 8.218407461554972189241372386597816393245e307);
}

TEST_F(model_curves_expm1_integration_test_t, overflowing_value_is_admitted_as_positive_infinity)
{
    EXPECT_EQ(curve(value_overflow), inf);
}

TEST_F(model_curves_expm1_integration_test_t, final_coordinate_is_admitted)
{
    EXPECT_EQ(curve(max), inf);
}

TEST_F(model_curves_expm1_integration_test_t, zero_tangent_is_valid_where_slope_overflows)
{
    EXPECT_EQ(curve(jet_t{slope_overflow, 0.0}), (jet_t{curve(slope_overflow), 0.0}));
}

struct model_curves_expm1_finite_tangent_test_t : model_curves_expm1_integration_test_t, WithParamInterface<float_t>
{};

TEST_P(model_curves_expm1_finite_tangent_test_t, overflowing_value_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{value_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::positive_infinite_primal, value_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_expm1_finite_tangent_test_t, Values(1.0, -1.0, 0.0));

struct model_curves_expm1_unit_tangent_test_t : model_curves_expm1_integration_test_t, WithParamInterface<float_t>
{};

TEST_P(model_curves_expm1_unit_tangent_test_t, overflowing_slope_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{slope_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_derivative, slope_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_expm1_unit_tangent_test_t, Values(1.0, -1.0));

// the slope here is 4, so only its product with the tangent overflows
TEST_P(model_curves_expm1_unit_tangent_test_t, overflowing_product_with_finite_slope_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{0.0, GetParam() * max / 2})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_derivative, 0.0)));
}

struct model_curves_expm1_nonfinite_tangent_test_t : model_curves_expm1_integration_test_t, WithParamInterface<float_t>
{};

// evaluating first would report positive_infinite_primal
TEST_P(model_curves_expm1_nonfinite_tangent_test_t, is_rejected_before_overflowing_value)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{value_overflow, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(error_t::nonfinite_input_tangent, value_overflow)));
}

INSTANTIATE_TEST_SUITE_P(tangents, model_curves_expm1_nonfinite_tangent_test_t,
    Values(model_curves_expm1_test_t::inf, -model_curves_expm1_test_t::inf, std::numeric_limits<float_t>::quiet_NaN()));

struct model_curves_expm1_outside_domain_test_t : model_curves_expm1_integration_test_t, WithParamInterface<float_t>
{};

TEST_P(model_curves_expm1_outside_domain_test_t, input_is_rejected)
{
    EXPECT_THAT([&] { static_cast<void>(curve(GetParam())); },
        throws_diagnostic<diagnostic_t>(Field(&diagnostic_t::reason, error_t::input_outside_domain)));
}

INSTANTIATE_TEST_SUITE_P(inputs, model_curves_expm1_outside_domain_test_t,
    Values(-std::numeric_limits<float_t>::denorm_min(), model_curves_expm1_test_t::inf, -model_curves_expm1_test_t::inf,
        std::numeric_limits<float_t>::quiet_NaN()));

//
// construction
//

struct model_curves_expm1_valid_scale_test_t : model_curves_expm1_test_t, WithParamInterface<float_t>
{};

TEST_P(model_curves_expm1_valid_scale_test_t, is_admitted)
{
    EXPECT_TRUE(sut_t::construct(params_t{.speed_scale = GetParam()}));
}

INSTANTIATE_TEST_SUITE_P(boundaries, model_curves_expm1_valid_scale_test_t,
    Values(std::numeric_limits<float_t>::denorm_min(), model_curves_expm1_test_t::max));

struct expm1_rejection_t
{
    char const* name;
    float_t speed_scale;
    expm1_error_t error;
};

struct model_curves_expm1_rejection_test_t : model_curves_expm1_test_t, WithParamInterface<expm1_rejection_t>
{};

TEST_P(model_curves_expm1_rejection_test_t, reports_reason)
{
    auto const result = sut_t::construct(params_t{.speed_scale = GetParam().speed_scale});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

expm1_rejection_t const expm1_rejections[] = {
    {"nan", std::numeric_limits<float_t>::quiet_NaN(), expm1_error_t::speed_scale_not_finite},
    {"infinity", model_curves_expm1_test_t::inf, expm1_error_t::speed_scale_not_finite},
    {"negative_infinity", -model_curves_expm1_test_t::inf, expm1_error_t::speed_scale_not_finite},
    {"zero", 0.0, expm1_error_t::speed_scale_not_positive},
    {"smallest_negative", -std::numeric_limits<float_t>::denorm_min(), expm1_error_t::speed_scale_not_positive},
};
INSTANTIATE_TEST_SUITE_P(params, model_curves_expm1_rejection_test_t, ValuesIn(expm1_rejections),
    test_name_generator_t<expm1_rejection_t>{});

//
// evaluation preconditions
//
// These are debug assertions. Release builds do not check them.
//

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

TEST_F(model_curves_expm1_test_t, negative_input_asserts)
{
    EXPECT_DEATH(static_cast<void>(sut(-limits_t::denorm_min())), "input must be nonnegative");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::model::curves
