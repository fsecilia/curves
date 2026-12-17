// SPDX-License-Identifier: MIT

/// \file
/// \brief drives invalid curve results through the production gain compiler
///
/// Every stage here is the production one except the curve. The curve is synthetic, so each failure happens at a chosen
/// sample and does not depend on how a math library rounds.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/shaping/construction/common_output_builder.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using reason_t = shaping::curve_evaluation_error_t;
using operation_t = shaping::curve_evaluation_operation_t;
using interpretation_t = model::curve_interpretation_t;

constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
constexpr auto max_value = std::numeric_limits<scalar_t>::max();

// gentle line that returns one wrong scalar, one wrong tangent, and chosen critical points
struct synthetic_evaluator_t
{
    using scalar_t = construction::scalar_t;

    static constexpr auto nowhere = scalar_t{-1};
    static constexpr auto slope = scalar_t{1} / scalar_t{512};

    scalar_t scalar_defect_input = nowhere;
    scalar_t scalar_defect{};
    scalar_t tangent_defect_input = nowhere;
    scalar_t tangent_defect{};
    bool all_tangents_defective = false;
    scalar_t intercept = scalar_t{1};
    std::vector<scalar_t> knots{};

    auto operator()(scalar_t x) const -> scalar_t
    {
        return x == scalar_defect_input ? scalar_defect : intercept + slope * x;
    }

    auto operator()(jet_t x) const -> jet_t
    {
        auto const is_defective = all_tangents_defective || primal(x) == tangent_defect_input;
        return {(*this)(primal(x)), is_defective ? tangent_defect : slope * tangent(x)};
    }

    auto input_domain() const noexcept -> model::input_domain_t<scalar_t> { return {0.0, max_value}; }
    auto critical_points() const -> std::vector<scalar_t> { return knots; }
};

struct gain_compiler_synthetic_curve_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using x_t = spline_policy_t::x_t;
    using common_output_builder_t = shaping::construction::common_output_builder_t<scalar_t>;
    using antiderivative_factory_t = quadrature::antiderivative_factory_t<scalar_t>;
    using sensitivity_target_builder_t = spline::sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using generator_factory_t = spline::spline_generator_factory_t<spline_policy_t>;
    using spline_factory_t = spline::spline_factory_t<spline_policy_t, generator_factory_t>;

    // replaces the registered curve, then shapes the synthetic one as production does
    struct synthetic_curve_builder_t
    {
        using error_t = common_output_builder_t::error_t;

        synthetic_evaluator_t const* evaluator;
        common_output_builder_t shape_curve{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};

        auto operator()(auto const&, model::common_curve_config_t const& config, scalar_t domain_end) const
        {
            return shape_curve(shaping::curve_evaluator_t{*evaluator}, config, domain_end);
        }
    };

    using sut_t = gain_compiler_t<spline_policy_t, synthetic_curve_builder_t, critical_point_builder_t<scalar_t, x_t>,
        spline::gain_curve_target_builder_t, sensitivity_target_builder_t, spline_factory_t>;
    using error_t = sut_t::error_t;
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto midpoint = domain_end / scalar_t{2};

    // first quadrature sample over the whole domain
    static auto quadrature_node() -> scalar_t
    {
        return domain_end - midpoint * quadrature::rules::gauss_kronrod_t<scalar_t>::endpoint_distances[0];
    }

    // first residual sample over the whole domain, as rounded by the fixed-point input format
    static auto residual_node() -> scalar_t
    {
        return from_fixed<scalar_t>(to_fixed<x_t>(spline_policy_t::node_generator_t{}()[0] * domain_end));
    }

    auto compile(interpretation_t interpretation) -> sut_t::result_t
    {
        auto& config = std::get<0>(curves.configs);
        config.interpretation.value(interpretation);
        config.common = common;
        return sut(gain, curves);
    }

    synthetic_evaluator_t evaluator;
    model::common_curve_config_t common;
    model::curves_t curves;
    pipeline_t::gain_t gain{};

    sut_t const sut{
        .shape_curve = {.evaluator = &evaluator},
        .build_critical_points = {},
        .build_gain_target = {},
        .build_sensitivity_target = {
            .build_antiderivative = {},
            .gain_tolerance = spline_policy_t::sensitivity_gain_tolerance,
            .depth_limit = spline_policy_t::sensitivity_depth_limit,
        },
        .build_spline = {.create_generator = {}},
    };
};

struct evaluation_failure_case_t
{
    char const* name;
    interpretation_t interpretation;
    synthetic_evaluator_t evaluator;
    scalar_t scale;
    reason_t reason;
    operation_t operation;
    scalar_t coordinate;
};

auto evaluation_failure_cases() -> std::vector<evaluation_failure_case_t>
{
    using fixture_t = gain_compiler_synthetic_curve_test_t;
    auto const scalar_defect = [](scalar_t input, scalar_t output) {
        return synthetic_evaluator_t{.scalar_defect_input = input, .scalar_defect = output};
    };
    auto const tangent_defect = [](scalar_t input, scalar_t output) {
        return synthetic_evaluator_t{.tangent_defect_input = input, .tangent_defect = output};
    };
    auto const gain = interpretation_t::gain;
    auto const sensitivity = interpretation_t::sensitivity;
    auto const end = fixture_t::domain_end;
    auto const middle = fixture_t::midpoint;
    auto const residual = fixture_t::residual_node();
    auto const quadrature = fixture_t::quadrature_node();
    auto const evaluation = operation_t::evaluation;
    auto const validation = operation_t::output_validation;

    return {
        {"gain_nan_at_domain_end", gain, scalar_defect(end, nan_value), 1.0, reason_t::nan, evaluation, end},
        {"gain_nan_at_residual_sample", gain, scalar_defect(residual, nan_value), 1.0, reason_t::nan, evaluation,
            residual},
        {"gain_negative_at_residual_sample", gain, scalar_defect(residual, -0.5), 1.0, reason_t::negative_finite_result,
            evaluation, residual},
        {"gain_overflow_at_residual_sample", gain, scalar_defect(residual, inf_value), 1.0,
            reason_t::positive_infinite_primal, validation, residual},
        {"gain_scale_overflow_at_residual_sample", gain, scalar_defect(residual, max_value), 2.0,
            reason_t::positive_infinite_primal, validation, residual},
        {"gain_nan_primal_at_jet_sample", gain, scalar_defect(middle, nan_value), 1.0, reason_t::nan, evaluation,
            middle},
        {"gain_infinite_derivative", gain, tangent_defect(middle, inf_value), 1.0, reason_t::nonfinite_derivative,
            evaluation, middle},
        {"gain_scale_overflow_in_derivative", gain, tangent_defect(middle, max_value), 2.0,
            reason_t::nonfinite_derivative, validation, middle},
        {"sensitivity_nan_at_domain_end", sensitivity, scalar_defect(end, nan_value), 1.0, reason_t::nan, evaluation,
            end},
        {"sensitivity_nan_at_quadrature_sample", sensitivity, scalar_defect(quadrature, nan_value), 1.0, reason_t::nan,
            evaluation, quadrature},
        {"sensitivity_negative_at_quadrature_sample", sensitivity, scalar_defect(quadrature, -0.5), 1.0,
            reason_t::negative_finite_result, evaluation, quadrature},
        {"sensitivity_overflow_at_quadrature_sample", sensitivity, scalar_defect(quadrature, inf_value), 1.0,
            reason_t::positive_infinite_primal, validation, quadrature},
        {"sensitivity_scale_overflow_at_quadrature_sample", sensitivity, scalar_defect(quadrature, max_value), 2.0,
            reason_t::positive_infinite_primal, validation, quadrature},
    };
}

struct gain_compiler_evaluation_failure_test_t : gain_compiler_synthetic_curve_test_t,
                                                 WithParamInterface<evaluation_failure_case_t>
{
    auto SetUp() -> void override
    {
        // compile once, so the failing run has published data it could damage
        ASSERT_TRUE(compile(GetParam().interpretation));
        evaluator = GetParam().evaluator;
        common.scale.output.value(GetParam().scale);
    }
};

TEST_P(gain_compiler_evaluation_failure_test_t, reports_reason_operation_and_coordinate)
{
    auto const expected = error_t{.detail = evaluation_diagnostic_t{
                                      .reason = GetParam().reason,
                                      .operation = GetParam().operation,
                                      .coordinate = GetParam().coordinate,
                                  }};

    EXPECT_EQ(compile(GetParam().interpretation), (sut_t::result_t{std::unexpected{expected}}));
}

TEST_P(gain_compiler_evaluation_failure_test_t, preserves_published_gain_and_recovers)
{
    auto const published = gain;

    ASSERT_FALSE(compile(GetParam().interpretation));
    EXPECT_EQ(gain, published);

    evaluator = {};
    common = {};
    EXPECT_TRUE(compile(GetParam().interpretation));
    EXPECT_EQ(gain, published);
}

INSTANTIATE_TEST_SUITE_P(samples, gain_compiler_evaluation_failure_test_t, ValuesIn(evaluation_failure_cases()),
    test_name_generator_t<evaluation_failure_case_t>{});

struct gain_compiler_endpoint_overflow_test_t : gain_compiler_synthetic_curve_test_t,
                                                WithParamInterface<interpretation_t>
{};

TEST_P(gain_compiler_endpoint_overflow_test_t, domain_end_overflow_remains_a_shaping_error)
{
    evaluator.scalar_defect_input = domain_end;
    evaluator.scalar_defect = inf_value;

    auto const expected
        = error_t{.detail = shaping::construction::common_output_error_t::scaled_domain_end_not_representable};
    EXPECT_EQ(compile(GetParam()), (sut_t::result_t{std::unexpected{expected}}));
}

INSTANTIATE_TEST_SUITE_P(interpretations, gain_compiler_endpoint_overflow_test_t,
    Values(interpretation_t::gain, interpretation_t::sensitivity));

struct gain_compiler_seed_budget_test_t : gain_compiler_synthetic_curve_test_t, WithParamInterface<interpretation_t>
{
    // places knots 1/2 apart from the origin; the last of interval_count intervals covers the rest of the domain
    static auto knots(int_t interval_count) -> std::vector<scalar_t>
    {
        auto result = std::vector<scalar_t>{};
        for (auto i = int_t{1}; i < interval_count; ++i) result.push_back(static_cast<scalar_t>(i) / 2);
        return result;
    }

    static constexpr auto budget = int_t{spline_policy_t::max_segment_count};
};

TEST_P(gain_compiler_seed_budget_test_t, partition_at_budget_compiles)
{
    evaluator.knots = knots(budget);
    EXPECT_TRUE(compile(GetParam()));
}

TEST_P(gain_compiler_seed_budget_test_t, partition_over_budget_preserves_published_gain_and_recovers)
{
    ASSERT_TRUE(compile(GetParam()));
    auto const published = gain;

    evaluator.knots = knots(budget + 1);
    auto const expected = error_t{.detail = spline::spline_construction_error_t<x_t>{
                                      .reason = spline::spline_construction_error_reason_t::segment_budget_exhausted,
                                      .left = x_t{0},
                                      .right = spline_policy_t::domain_end_fixed,
                                  }};
    EXPECT_EQ(compile(GetParam()), (sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator.knots = {};
    EXPECT_TRUE(compile(GetParam()));
    EXPECT_EQ(gain, published);
}

INSTANTIATE_TEST_SUITE_P(
    interpretations, gain_compiler_seed_budget_test_t, Values(interpretation_t::gain, interpretation_t::sensitivity));

// Every sample of this curve is finite and passes validation, but adding two of them overflows.
TEST_F(gain_compiler_synthetic_curve_test_t, real_rule_failure_preserves_published_gain_and_recovers)
{
    ASSERT_TRUE(compile(interpretation_t::sensitivity));
    auto const published = gain;

    evaluator.intercept = scalar_t{0.75} * max_value;
    auto const expected = error_t{.detail = quadrature::rule_error_t<scalar_t>{
                                      .reason = quadrature::rule_error_reason_t::result_not_finite,
                                      .operation = quadrature::rule_operation_t::integrate,
                                      .left = 0.0,
                                      .right = domain_end,
                                  }};
    EXPECT_EQ(compile(interpretation_t::sensitivity), (sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
    EXPECT_EQ(gain, published);
}

// The whole area is 0.9 of the largest scalar. One child samples the spike at its center, which adds 0.15 more. The
// rule accepts every interval, so only adaptive refinement can report this.
TEST_F(gain_compiler_synthetic_curve_test_t, real_adaptive_failure_preserves_published_gain_and_recovers)
{
    ASSERT_TRUE(compile(interpretation_t::sensitivity));
    auto const published = gain;

    evaluator.intercept = scalar_t{0.9} * max_value / domain_end;
    evaluator.scalar_defect_input = midpoint / scalar_t{2};
    evaluator.scalar_defect = evaluator.intercept + scalar_t{0.0112} * max_value;
    auto const expected = error_t{.detail = quadrature::adaptive_error_t<scalar_t>{
                                      .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
                                      .left = 0.0,
                                      .right = domain_end,
                                  }};
    EXPECT_EQ(compile(interpretation_t::sensitivity), (sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
    EXPECT_EQ(gain, published);
}

// The production partition builder keeps both adjacent knots. The partition is valid, but the interval between them
// cannot be split. The interval before them is accepted first, so the failure interrupts a partly built result.
TEST_F(gain_compiler_synthetic_curve_test_t, adjacent_knots_preserve_published_gain_and_recover)
{
    ASSERT_TRUE(compile(interpretation_t::sensitivity));
    auto const published = gain;

    auto const left = scalar_t{64};
    auto const right = std::nextafter(left, domain_end);
    evaluator.knots = {left, right};
    auto const expected = error_t{.detail = quadrature::adaptive_error_t<scalar_t>{
                                      .reason = quadrature::adaptive_error_reason_t::no_interior_midpoint,
                                      .left = left,
                                      .right = right,
                                  }};
    EXPECT_EQ(compile(interpretation_t::sensitivity), (sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
    EXPECT_EQ(gain, published);
}

// replaces partition building, because the production builder cannot emit an invalid scalar partition
struct gain_compiler_invalid_partition_test_t : gain_compiler_synthetic_curve_test_t
{
    struct unchecked_point_builder_t
    {
        using result_t = critical_point_builder_t<scalar_t, x_t>::result_t;

        std::vector<scalar_t> const* integration;

        auto operator()(auto const&, scalar_t) const -> result_t { return {.integration = *integration, .spline = {}}; }
    };

    using unchecked_sut_t = gain_compiler_t<spline_policy_t, synthetic_curve_builder_t, unchecked_point_builder_t,
        spline::gain_curve_target_builder_t, sensitivity_target_builder_t, spline_factory_t>;

    std::vector<scalar_t> integration;
    unchecked_sut_t const unchecked_sut{
        .shape_curve = sut.shape_curve,
        .build_critical_points = {.integration = &integration},
        .build_gain_target = sut.build_gain_target,
        .build_sensitivity_target = sut.build_sensitivity_target,
        .build_spline = sut.build_spline,
    };
};

TEST_F(gain_compiler_invalid_partition_test_t, real_quadrature_failure_preserves_published_gain_and_recovers)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    ASSERT_TRUE(unchecked_sut(gain, curves));
    auto const published = gain;

    integration = {4.0, 2.0};
    auto const expected = error_t{.detail = quadrature::partition_error_t<scalar_t>{
                                      .reason = quadrature::partition_error_reason_t::critical_points_not_increasing,
                                      .index = 1,
                                      .coordinate = 2.0,
                                  }};
    EXPECT_EQ(unchecked_sut(gain, curves), (unchecked_sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    integration = {};
    EXPECT_TRUE(unchecked_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

// the transfer derivative at zero is G(0), so a curve with a vertical tangent there is still usable
TEST_F(gain_compiler_synthetic_curve_test_t, gain_does_not_request_derivative_at_origin)
{
    evaluator.tangent_defect_input = 0.0;
    evaluator.tangent_defect = inf_value;
    EXPECT_TRUE(compile(interpretation_t::gain));
}

TEST_F(gain_compiler_synthetic_curve_test_t, sensitivity_never_requests_authored_derivative)
{
    evaluator.all_tangents_defective = true;
    evaluator.tangent_defect = nan_value;
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
}

} // namespace
} // namespace crv::pipeline::configuration::construction
