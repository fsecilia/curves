// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "power_law.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>

namespace crv::model::curves {
namespace {

using real_t = float_t;
using params_t = power_law_params_t<real_t>;
using sut_t = power_law_t<real_t>;
using curve_t = shaping::curve_evaluator_t<sut_t>;
using jet_t = crv::jet_t<real_t>;

static_assert(is_curve<curve_t, real_t>);

struct model_curves_power_law_test_t : Test
{
    static constexpr auto p = real_t{2};
    static constexpr auto df = real_t{1.3};
};

TEST_F(model_curves_power_law_test_t, zero_power_is_exact_constant_at_origin)
{
    auto const sut = sut_t::construct(params_t{p, 0.0}).value();
    EXPECT_EQ(sut(0.0), 1.0);
}

TEST_F(model_curves_power_law_test_t, zero_power_is_exact_constant_away_from_origin)
{
    auto const sut = sut_t::construct(params_t{p, 0.0}).value();
    EXPECT_EQ(sut(256.0), 1.0);
}

TEST_F(model_curves_power_law_test_t, scalar_origin_is_zero_for_fractional_power)
{
    auto const sut = sut_t::construct(params_t{p, 0.5}).value();
    EXPECT_EQ(sut(0.0), 0.0);
}

TEST_F(model_curves_power_law_test_t, unit_power_is_exact_linear_member)
{
    auto const sut = sut_t::construct(params_t{p, 1.0}).value();
    EXPECT_EQ(sut(8.0), 4.0);
}

TEST_F(model_curves_power_law_test_t, pivot_has_unit_output)
{
    auto const sut = sut_t::construct(params_t{p, 0.37}).value();
    EXPECT_EQ(sut(p), 1.0);
}

TEST_F(model_curves_power_law_test_t, integer_power_matches_known_value)
{
    auto const sut = sut_t::construct(params_t{p, 2.0}).value();
    EXPECT_DOUBLE_EQ(sut(4.0), 4.0);
}

TEST_F(model_curves_power_law_test_t, fractional_power_matches_known_value)
{
    auto const sut = sut_t::construct(params_t{p, 0.5}).value();
    EXPECT_DOUBLE_EQ(sut(8.0), 2.0);
}

TEST_F(model_curves_power_law_test_t, increases_on_positive_domain)
{
    auto const sut = sut_t::construct(params_t{p, 0.5}).value();
    EXPECT_LT(sut(p / 2.0), sut(p * 2.0));
}

TEST_F(model_curves_power_law_test_t, jet_derivative_matches_closed_form_away_from_origin)
{
    auto const y = sut_t::construct(params_t{p, 0.5}).value()(jet_t{8.0, df});
    EXPECT_DOUBLE_EQ(y.df, df * 0.125);
}

TEST_F(model_curves_power_law_test_t, zero_power_jet_is_exact_constant)
{
    auto const y = sut_t::construct(params_t{p, 0.0}).value()(jet_t{8.0, df});
    EXPECT_EQ(y, (jet_t{1.0, 0.0}));
}

TEST_F(model_curves_power_law_test_t, unit_power_jet_is_exact_linear_member)
{
    auto const y = sut_t::construct(params_t{p, 1.0}).value()(jet_t{8.0, df});
    EXPECT_EQ(y, (jet_t{4.0, df / p}));
}

TEST_F(model_curves_power_law_test_t, unit_power_has_finite_origin_derivative)
{
    auto const y = sut_t::construct(params_t{p, 1.0}).value()(jet_t{0.0, df});
    EXPECT_DOUBLE_EQ(y.df, df / p);
}

TEST_F(model_curves_power_law_test_t, superlinear_power_has_zero_origin_derivative)
{
    auto const y = sut_t::construct(params_t{p, 2.0}).value()(jet_t{0.0, df});
    EXPECT_EQ(y.df, 0.0);
}

TEST_F(model_curves_power_law_test_t, fractional_power_exposes_origin_derivative_singularity)
{
    auto const y = sut_t::construct(params_t{p, 0.5}).value()(jet_t{0.0, df});
    EXPECT_TRUE(std::isinf(y.df));
}

TEST_F(model_curves_power_law_test_t, input_domain_rejects_negative_finite_input)
{
    auto const sut = sut_t::construct(params_t{1.0, 2.0}).value();
    EXPECT_FALSE(sut.input_domain().contains(std::nextafter(0.0, -1.0)));
}

TEST_F(model_curves_power_law_test_t, input_domain_contains_origin)
{
    auto const sut = sut_t::construct(params_t{1.0, 0.5}).value();
    EXPECT_TRUE(sut.input_domain().contains(0.0));
}

TEST_F(model_curves_power_law_test_t, input_domain_accepts_large_finite_input_even_when_scalar_output_overflows)
{
    auto const sut = sut_t::construct(params_t{1.0, 256.0}).value();
    auto const input = std::numeric_limits<real_t>::max();
    EXPECT_TRUE(sut.input_domain().contains(input));
    EXPECT_FALSE(std::isfinite(sut(input)));
}

TEST_F(model_curves_power_law_test_t, evaluation_exposes_scalar_frontier)
{
    auto const sut = curve_t{sut_t::construct(params_t{1.0, 256.0}).value()};
    auto const input = std::numeric_limits<real_t>::max();
    EXPECT_EQ(sut(input), std::numeric_limits<real_t>::infinity());
}

TEST_F(model_curves_power_law_test_t, input_domain_rejects_nonfinite_input)
{
    auto const sut = sut_t::construct(params_t{1.0, 2.0}).value();
    EXPECT_FALSE(sut.input_domain().contains(std::numeric_limits<real_t>::infinity()));
}

TEST_F(model_curves_power_law_test_t, has_no_interior_critical_points)
{
    auto const sut = sut_t::construct(params_t{p, 2.0}).value();
    EXPECT_TRUE(sut.critical_points().empty());
}

TEST_F(model_curves_power_law_test_t, config_constraint_rejects_nonpositive_p)
{
    auto const config = power_law_config_t{};
    EXPECT_GT(config.unit_speed.constraint()(0.0), 0.0);
}

TEST_F(model_curves_power_law_test_t, config_constraint_accepts_zero_g)
{
    auto const config = power_law_config_t{};
    EXPECT_EQ(config.power.constraint()(0.0), 0.0);
}

TEST_F(model_curves_power_law_test_t, config_constraint_rejects_negative_g)
{
    auto const config = power_law_config_t{};
    EXPECT_EQ(config.power.constraint()(-1.0), 0.0);
}

TEST_F(model_curves_power_law_test_t, to_params_preserves_p_and_g)
{
    auto config = power_law_config_t{};
    config.unit_speed.value(3.5);
    config.power.value(0.25);

    EXPECT_EQ(to_params<real_t>(config), (params_t{3.5, 0.25}));
}

//
// construction
//

struct power_law_admission_t
{
    char const* name;
    power_law_params_t<float_t> params;
};

struct model_curves_power_law_admission_test_t : model_curves_power_law_test_t,
                                                 WithParamInterface<power_law_admission_t>
{};

// f(p) = 1 for every power, including 0
TEST_P(model_curves_power_law_admission_test_t, constructs_curve_through_unit_speed)
{
    auto const result = sut_t::construct(GetParam().params);
    ASSERT_TRUE(result);
    EXPECT_EQ((*result)(GetParam().params.unit_speed), 1.0);
}

power_law_admission_t const power_law_admissions[] = {
    {"zero_power", {2.0, 0.0}},
    {"smallest_power", {2.0, std::numeric_limits<float_t>::denorm_min()}},
    {"largest_power", {2.0, std::numeric_limits<float_t>::max()}},
    {"smallest_unit_speed", {std::numeric_limits<float_t>::denorm_min(), 0.5}},
    {"largest_unit_speed", {std::numeric_limits<float_t>::max(), 0.5}},
};
INSTANTIATE_TEST_SUITE_P(params, model_curves_power_law_admission_test_t, ValuesIn(power_law_admissions),
    test_name_generator_t<power_law_admission_t>{});

struct power_law_rejection_t
{
    char const* name;
    power_law_params_t<float_t> params;
    power_law_error_t error;
};

struct model_curves_power_law_rejection_test_t : model_curves_power_law_test_t,
                                                 WithParamInterface<power_law_rejection_t>
{};

TEST_P(model_curves_power_law_rejection_test_t, reports_reason)
{
    auto const result = sut_t::construct(GetParam().params);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

auto power_law_rejections() -> std::vector<power_law_rejection_t>
{
    using limits_t = std::numeric_limits<float_t>;
    using enum power_law_error_t;
    return {
        {"unit_speed_nan", {limits_t::quiet_NaN(), 1.0}, unit_speed_not_finite},
        {"unit_speed_infinity", {limits_t::infinity(), 1.0}, unit_speed_not_finite},
        {"unit_speed_zero", {0.0, 1.0}, unit_speed_not_positive},
        {"unit_speed_smallest_negative", {-limits_t::denorm_min(), 1.0}, unit_speed_not_positive},
        {"power_nan", {1.0, limits_t::quiet_NaN()}, power_not_finite},
        {"power_infinity", {1.0, limits_t::infinity()}, power_not_finite},
        {"power_smallest_negative", {1.0, -limits_t::denorm_min()}, power_negative},
    };
}
INSTANTIATE_TEST_SUITE_P(params, model_curves_power_law_rejection_test_t, ValuesIn(power_law_rejections()),
    test_name_generator_t<power_law_rejection_t>{});

} // namespace
} // namespace crv::model::curves
