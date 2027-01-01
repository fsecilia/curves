// SPDX-License-Identifier: MIT

/// \file
/// \brief drives invalid curve results through the production gain compiler
///
/// Every stage here is the production one except the curve. The curve is synthetic, so each failure happens at a chosen
/// sample and does not depend on how a math library rounds.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/compiler.hpp>
#include <crv/pipeline/configuration/construction/config_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/pipeline/configuration/construction/output_transform_builder.hpp>
#include <crv/pipeline/control/session.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using reason_t = shaping::curve_evaluation_error_t;
using operation_t = shaping::curve_evaluation_operation_t;
using interpretation_t = curves::curve_interpretation_t;

constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
constexpr auto max_value = std::numeric_limits<scalar_t>::max();

// gentle line that returns one wrong scalar, one wrong tangent, an optional step, and chosen critical points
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
    scalar_t step_input = nowhere;
    scalar_t step{};
    std::vector<scalar_t> knots{};

    auto operator()(scalar_t x) const -> scalar_t
    {
        if (x == scalar_defect_input) return scalar_defect;
        return intercept + slope * x + (x < step_input ? scalar_t{0} : step);
    }

    auto operator()(jet_t x) const -> jet_t
    {
        auto const is_defective = all_tangents_defective || primal(x) == tangent_defect_input;
        return {(*this)(primal(x)), is_defective ? tangent_defect : slope * tangent(x)};
    }

    auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return {0.0, max_value}; }
    auto critical_points() const -> std::vector<scalar_t> { return knots; }
};

struct gain_compiler_synthetic_curve_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using x_t = spline_policy_t::x_t;
    using curve_factory_t = model::authored_curve_factory_t<scalar_t>;
    using common_input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<scalar_t>;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using sensitivity_target_builder_t = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using point_builder_t
        = model::construction::critical_point_builder_t<scalar_t, antiderivative_factory_t::default_rule_t>;
    using generator_factory_t = spline::spline_generator_factory_t<spline_policy_t>;
    using spline_factory_t = spline::spline_factory_t<spline_policy_t, generator_factory_t>;

    // builds a curve from a valid config as production does, except for how it is shaped
    template <typename output_builder_t>
    using curve_builder_t = model::construction::authored_curve_builder_t<scalar_t,
        model::construction::curve_admitter_t, curve_factory_t, common_input_builder_t, output_builder_t>;

    // replaces the configured curve, then shapes the synthetic one as production does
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

    using sut_t = gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<synthetic_curve_builder_t>,
            point_builder_t, target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;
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
        .build_target = {
            .build_curve = {
                .admit_curves = {},
                .create_curve = {},
                .shape_input = {},
                .shape_curve = {.evaluator = &evaluator},
            },
            .build_critical_points = {},
            .build_gain_target = {},
            .build_sensitivity_target = {
                .build_antiderivative = {},
                .gain_tolerance = spline_policy_t::target_policy_t::sensitivity_gain_tolerance,
                .first_query = spline_policy_t::target_policy_t::sensitivity_first_query,
                .depth_limit = spline_policy_t::target_policy_t::sensitivity_depth_limit,
            },
        },
        .fit_gain = {.build_spline = {.create_generator = {}}},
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
        = error_t{.detail = model::construction::common_output_error_t::scaled_domain_end_not_representable};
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

// The knots snap to adjacent fixed coordinates, so the spline seeds a valid one-quantum interval between them. Their
// hosted scalars are only two steps apart, which quadrature cannot resolve, so it partitions at the first one alone.
struct gain_compiler_one_quantum_knot_test_t : gain_compiler_synthetic_curve_test_t
{
    static constexpr auto left = scalar_t{0.5};
    static constexpr auto right = left + 0x1p-52;

    auto SetUp() -> void override { evaluator.knots = {left, right}; }

    auto has_segment(x_t origin, x_t end) const -> bool
    {
        auto const& locator = gain.segment_locator;
        for (auto i = int_t{0}; i < locator.segment_count(); ++i)
        {
            if (locator.segment_origin(i) == origin && locator.segment_end(i) == end) return true;
        }
        return false;
    }
};

TEST_F(gain_compiler_one_quantum_knot_test_t, knots_snap_to_adjacent_fixed_coordinates)
{
    EXPECT_EQ(to_fixed<x_t>(right) - to_fixed<x_t>(left), x_t::literal(1));
}

struct gain_compiler_one_quantum_segment_test_t : gain_compiler_one_quantum_knot_test_t,
                                                  WithParamInterface<interpretation_t>
{};

TEST_P(gain_compiler_one_quantum_segment_test_t, publishes_one_quantum_segment)
{
    ASSERT_TRUE(compile(GetParam()));
    EXPECT_TRUE(has_segment(to_fixed<x_t>(left), to_fixed<x_t>(right)));
}

INSTANTIATE_TEST_SUITE_P(interpretations, gain_compiler_one_quantum_segment_test_t,
    Values(interpretation_t::gain, interpretation_t::sensitivity));

// Each half of the domain has an area of 0.9 of the largest scalar. The rule and refinement accept both, so only adding
// the second to the first can report this.
struct gain_compiler_cache_failure_test_t : gain_compiler_synthetic_curve_test_t
{
    static constexpr auto expected = quadrature::antiderivative_cache_error_t<scalar_t>{
        .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        .left = midpoint,
        .right = domain_end,
    };

    auto author_invalid_curve() -> void
    {
        evaluator.intercept = scalar_t{0.9} * max_value / midpoint;
        evaluator.knots = {midpoint};
    }
};

TEST_F(gain_compiler_cache_failure_test_t, real_failure_preserves_published_gain_and_recovers)
{
    ASSERT_TRUE(compile(interpretation_t::sensitivity));
    auto const published = gain;

    author_invalid_curve();
    EXPECT_EQ(compile(interpretation_t::sensitivity), (sut_t::result_t{std::unexpected{error_t{.detail = expected}}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
    EXPECT_EQ(gain, published);
}

// Quadrature splits at critical points, so it only sees smooth pieces of a curve that reports its steps. A unit step
// that is not reported leaves nothing smooth to converge on. Refinement narrows the intervals around it until it
// reaches a structural limit, so the real receipt is limited. Every sample is finite and valid.
struct gain_compiler_refinement_limit_test_t : gain_compiler_synthetic_curve_test_t
{
    static constexpr auto step_input = scalar_t{100.3};
    static constexpr auto step = scalar_t{1};

    auto author_step() -> void
    {
        evaluator.step_input = step_input;
        evaluator.step = step;
    }
};

// The interval around the step is too narrow to affect the gain by the time that refinement stops.
TEST_F(gain_compiler_refinement_limit_test_t, unreported_step_compiles_and_reports_harmless_error)
{
    author_step();

    auto const report = compile(interpretation_t::sensitivity);

    ASSERT_TRUE(report);
    EXPECT_TRUE(report->integration_error);
    EXPECT_FALSE(report->integration_warning());
}

// reporting the same step splits the integral there, which leaves both sides smooth
TEST_F(gain_compiler_refinement_limit_test_t, reported_step_compiles)
{
    author_step();
    evaluator.knots = {step_input};

    auto const report = compile(interpretation_t::sensitivity);

    ASSERT_TRUE(report);
    EXPECT_FALSE(report->integration_error);
}

// The production curve evaluator checks every sample itself, and a nonnegative curve cannot overflow a blended mean.
// The retained antiderivative is therefore never the first to find a defect in a validated curve. This omits the
// evaluator and output validation so that it is. Everything from quadrature onward is still the production graph.
struct gain_compiler_unvalidated_curve_test_t : gain_compiler_synthetic_curve_test_t
{
    struct unvalidated_curve_builder_t
    {
        using error_t = synthetic_curve_builder_t::error_t;

        synthetic_evaluator_t const* evaluator;

        auto operator()(auto const&, model::common_curve_config_t const&, scalar_t) const
            -> std::expected<synthetic_evaluator_t, error_t>
        {
            return *evaluator;
        }
    };

    using unvalidated_sut_t = gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<unvalidated_curve_builder_t>,
            point_builder_t, target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;

    unvalidated_sut_t const unvalidated_sut{
        .build_target = {
            .build_curve = {
                .admit_curves = {},
                .create_curve = {},
                .shape_input = {},
                .shape_curve = {.evaluator = &evaluator},
            },
            .build_critical_points = sut.build_target.build_critical_points,
            .build_gain_target = sut.build_target.build_gain_target,
            .build_sensitivity_target = sut.build_target.build_sensitivity_target,
        },
        .fit_gain = sut.fit_gain,
    };
};

struct target_evaluation_failure_case_t
{
    char const* name;
    scalar_t defect_input;
    gain_compiler_unvalidated_curve_test_t::error_t::detail_t expected;
};

struct gain_compiler_target_evaluation_failure_test_t : gain_compiler_unvalidated_curve_test_t,
                                                        WithParamInterface<target_evaluation_failure_case_t>
{
    // proves that construction does not sample the defect, so that only the retained antiderivative can find it
    auto SetUp() -> void override
    {
        std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
        ASSERT_TRUE(unvalidated_sut(gain, curves));
        evaluator.scalar_defect_input = GetParam().defect_input;
        evaluator.scalar_defect = inf_value;
        auto const target = sut.build_target.build_sensitivity_target(evaluator, domain_end);
        ASSERT_FALSE(target.refinement_limited);
    }
};

TEST_P(gain_compiler_target_evaluation_failure_test_t, preserves_published_gain_and_recovers)
{
    auto const published = gain;

    EXPECT_EQ(unvalidated_sut(gain, curves),
        (unvalidated_sut_t::result_t{std::unexpected{error_t{.detail = GetParam().expected}}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(unvalidated_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

auto target_evaluation_failure_cases() -> std::vector<target_evaluation_failure_case_t>
{
    using fixture_t = gain_compiler_unvalidated_curve_test_t;
    using antiderivative_error_t = quadrature::antiderivative_error_t<scalar_t>;
    using enum quadrature::antiderivative_operation_t;
    auto const integrand_not_finite = quadrature::antiderivative_error_reason_t::integrand_not_finite;
    auto const end = fixture_t::domain_end;
    auto const residual = fixture_t::residual_node();

    return {
        {"transfer_derivative_at_domain_end", end,
            antiderivative_error_t{.reason = integrand_not_finite, .operation = derivative, .coordinate = end}},
        // the rule finds this one, so its own diagnostic must survive
        {"nested_rule_failure", residual / 2,
            quadrature::rule_error_t<scalar_t>{
                .reason = quadrature::rule_error_reason_t::result_not_finite,
                .operation = quadrature::rule_operation_t::average,
                .left = 0.0,
                .right = residual,
            }},
    };
}
INSTANTIATE_TEST_SUITE_P(samples, gain_compiler_target_evaluation_failure_test_t,
    ValuesIn(target_evaluation_failure_cases()), test_name_generator_t<target_evaluation_failure_case_t>{});

// The residual audit samples the origin itself, but stays one step inside every other bound. A defect at the origin is
// therefore found during construction, before the retained antiderivative is used.
TEST_F(gain_compiler_unvalidated_curve_test_t, audit_failure_at_origin_preserves_published_gain_and_recovers)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    ASSERT_TRUE(unvalidated_sut(gain, curves));
    auto const published = gain;

    evaluator.scalar_defect_input = 0.0;
    evaluator.scalar_defect = inf_value;
    auto const expected = error_t{.detail = quadrature::adaptive_error_t<scalar_t>{
                                      .reason = quadrature::adaptive_error_reason_t::audit_sample_invalid,
                                      .left = 0.0,
                                      .right = domain_end,
                                  }};
    EXPECT_EQ(unvalidated_sut(gain, curves), (unvalidated_sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(unvalidated_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

// Connects the compilers above to the production configuration compiler and session. StrictMock rejects the apply
// request that a failed compilation must never send.
struct gain_compiler_session_test_t : gain_compiler_unvalidated_curve_test_t
{
    using attachment_id_t = control::attachment_id_t;
    using apply_result_t = std::expected<void, control::error_t>;
    using bypass_result_t = std::expected<void, control::error_t>;
    using devices_result_t = std::expected<std::vector<control::attachment_t>, control::error_t>;

    struct mock_client_t
    {
        virtual ~mock_client_t() = default;
        MOCK_METHOD(apply_result_t, apply, (attachment_id_t, runtime_t const&), (const));
    };
    StrictMock<mock_client_t> mock_client;

    struct client_t
    {
        using devices_result_t = gain_compiler_session_test_t::devices_result_t;
        using apply_result_t = gain_compiler_session_test_t::apply_result_t;
        using bypass_result_t = gain_compiler_session_test_t::bypass_result_t;
        using open_result_t = std::expected<client_t, control::error_t>;

        mock_client_t* mock;

        auto apply(attachment_id_t attachment, runtime_t const& runtime) const -> apply_result_t
        {
            return mock->apply(attachment, runtime);
        }
    };

    static constexpr auto attachment = attachment_id_t{17};

    model::device_t device;
    model::profile_t profile;

    auto SetUp() -> void override
    {
        device.dpi.value(1000);
        std::get<0>(profile.curves.configs).interpretation.value(interpretation_t::sensitivity);
    }

    template <typename gain_compiler_t> auto make_session(gain_compiler_t const& compile_gain)
    {
        using output_transform_builder_t
            = construction::output_transform_builder_t<pipeline::output_transform_t<pipeline_t::gain_t::y_t>>;
        using config_builder_t
            = construction::config_builder_t<velocity_scale_builder_t, half_life_builder_t, output_transform_builder_t>;
        using authored_validator_t = construction::authored_validator_t<half_life_builder_t>;
        using compiler_t = construction::compiler_t<authored_validator_t, config_builder_t, gain_compiler_t,
            pipeline_t::validator_t>;

        return control::generic::session_t<compiler_t, client_t>{
            compiler_t{
                .validate_authored = authored_validator_t{half_life_builder_t{}},
                .build_config
                = config_builder_t{velocity_scale_builder_t{}, half_life_builder_t{}, output_transform_builder_t{}},
                .compile_gain = compile_gain,
                .validate_runtime = pipeline_t::validator_t{},
            },
            client_t{&mock_client}};
    }

    auto expect_failure_then_recovery(auto const& session, error_t::detail_t const& expected) -> void
    {
        using session_t = std::remove_cvref_t<decltype(session)>;
        using compiler_error_t = session_t::compiler_error_t;

        EXPECT_EQ(session.apply(device, profile, attachment),
            (typename session_t::apply_result_t{
                std::unexpected{typename session_t::apply_error_t{compiler_error_t{error_t{.detail = expected}}}}}));
        Mock::VerifyAndClearExpectations(&mock_client);

        evaluator = {};
        EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));
        EXPECT_TRUE(session.apply(device, profile, attachment));
    }
};

TEST_F(gain_compiler_session_test_t, cache_failure_sends_nothing_and_corrected_curve_applies)
{
    evaluator.intercept = scalar_t{0.9} * max_value / midpoint;
    evaluator.knots = {midpoint};

    expect_failure_then_recovery(make_session(sut), gain_compiler_cache_failure_test_t::expected);
}

TEST_F(gain_compiler_session_test_t, limited_integration_is_applied_and_reported)
{
    using fixture_t = gain_compiler_refinement_limit_test_t;
    evaluator.step_input = fixture_t::step_input;
    evaluator.step = fixture_t::step;
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    auto const report = make_session(sut).apply(device, profile, attachment);

    ASSERT_TRUE(report);
    EXPECT_TRUE(report->integration_error);
}

TEST_F(gain_compiler_session_test_t, retained_evaluation_failure_sends_nothing_and_corrected_curve_applies)
{
    evaluator.scalar_defect_input = domain_end;
    evaluator.scalar_defect = inf_value;

    expect_failure_then_recovery(make_session(unvalidated_sut),
        quadrature::antiderivative_error_t<scalar_t>{
            .reason = quadrature::antiderivative_error_reason_t::integrand_not_finite,
            .operation = quadrature::antiderivative_operation_t::derivative,
            .coordinate = domain_end,
        });
}

// Follows the report of a real spline through the real compilers and session.
//
// The production tolerance is larger than any rounding-noise allowance, so no curve can need the allowance under it. A
// zero tolerance leaves nothing else, and changes only how closely the spline is refined.
struct gain_compiler_quality_session_test_t : gain_compiler_session_test_t, WithParamInterface<interpretation_t>
{
    using quality_report_t = sut_t::quality_report_t;

    struct zero_tolerance_policy_t : spline_policy_t
    {
        static constexpr auto spline_gain_tolerance = scalar_t{0};
    };
    using zero_tolerance_factory_t = spline::spline_factory_t<zero_tolerance_policy_t,
        spline::spline_generator_factory_t<zero_tolerance_policy_t>>;
    using zero_tolerance_sut_t = gain_compiler_t<zero_tolerance_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<synthetic_curve_builder_t>,
            point_builder_t, target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<zero_tolerance_policy_t, zero_tolerance_factory_t>>;

    zero_tolerance_sut_t const zero_tolerance_sut{
        .build_target = {
            .build_curve = {
                .admit_curves = {},
                .create_curve = {},
                .shape_input = {},
                .shape_curve = {.evaluator = &evaluator},
            },
            .build_critical_points = {},
            .build_gain_target = {},
            .build_sensitivity_target = sut.build_target.build_sensitivity_target,
        },
        .fit_gain = {.build_spline = {.create_generator = {}}},
    };

    auto SetUp() -> void override
    {
        gain_compiler_session_test_t::SetUp();
        std::get<0>(profile.curves.configs).interpretation.value(GetParam());
    }

    auto expect_client_apply(apply_result_t result = {}) -> void
    {
        EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(result));
    }
};

TEST_P(gain_compiler_quality_session_test_t, converged_curve_applies_without_excess)
{
    expect_client_apply();

    auto const result = make_session(sut).apply(device, profile, attachment);

    ASSERT_TRUE(result);
    EXPECT_EQ(result->spline.counts.total(), result->spline.counts.meets_requested_tolerance);
}

TEST_P(gain_compiler_quality_session_test_t, curve_within_rounding_noise_applies_without_excess)
{
    // falls between fixed values, so its error is not zero
    evaluator.intercept = 0.1;
    expect_client_apply();

    auto const result = make_session(zero_tolerance_sut).apply(device, profile, attachment);

    ASSERT_TRUE(result);
    EXPECT_GT(result->spline.counts.meets_effective_tolerance, 0);
    EXPECT_EQ(result->spline.counts.above_effective_tolerance(), 0);
}

INSTANTIATE_TEST_SUITE_P(interpretations, gain_compiler_quality_session_test_t,
    Values(interpretation_t::gain, interpretation_t::sensitivity));

// replaces partition building, because the production builder cannot emit an invalid scalar partition
struct gain_compiler_invalid_partition_test_t : gain_compiler_synthetic_curve_test_t
{
    struct unchecked_point_builder_t
    {
        using result_t = point_builder_t::result_t;

        std::vector<scalar_t> const* integration;

        auto operator()(auto const&, scalar_t) const -> result_t { return {.all = {}, .integration = *integration}; }
    };

    using unchecked_sut_t = gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<synthetic_curve_builder_t>,
            unchecked_point_builder_t, target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;

    std::vector<scalar_t> integration;
    unchecked_sut_t const unchecked_sut{
        .build_target = {
            .build_curve = sut.build_target.build_curve,
            .build_critical_points = {.integration = &integration},
            .build_gain_target = sut.build_target.build_gain_target,
            .build_sensitivity_target = sut.build_target.build_sensitivity_target,
        },
        .fit_gain = sut.fit_gain,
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

// The production point builder never leaves an interval that quadrature cannot assess, so these partitions are
// injected.
struct unassessable_partition_case_t
{
    char const* name;
    scalar_t right;
    quadrature::adaptive_error_reason_t reason;
};

struct gain_compiler_unassessable_partition_test_t : gain_compiler_invalid_partition_test_t,
                                                     WithParamInterface<unassessable_partition_case_t>
{
    static constexpr auto left = scalar_t{64};
};

// the interval before the knots is accepted first, so the failure interrupts a partly built result
TEST_P(gain_compiler_unassessable_partition_test_t, preserves_published_gain_and_recovers)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    ASSERT_TRUE(unchecked_sut(gain, curves));
    auto const published = gain;

    integration = {left, GetParam().right};
    auto const expected = error_t{.detail = quadrature::adaptive_error_t<scalar_t>{
                                      .reason = GetParam().reason,
                                      .left = left,
                                      .right = GetParam().right,
                                  }};
    EXPECT_EQ(unchecked_sut(gain, curves), (unchecked_sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    integration = {};
    EXPECT_TRUE(unchecked_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

unassessable_partition_case_t const unassessable_partition_cases[] = {
    {"adjacent", 0x1.0000000000001p6, quadrature::adaptive_error_reason_t::no_interior_midpoint},
    {"two_steps_apart", 0x1.0000000000002p6, quadrature::adaptive_error_reason_t::unresolved_parent_geometry},
};
INSTANTIATE_TEST_SUITE_P(knots, gain_compiler_unassessable_partition_test_t, ValuesIn(unassessable_partition_cases),
    test_name_generator_t<unassessable_partition_case_t>{});

struct target_failure_case_t
{
    char const* name;
    synthetic_evaluator_t evaluator;
    target::curve_target_error_t<scalar_t> error;
};

// Every sample of these curves is finite and passes shaped-output validation. Only multiplying by the coordinate can
// fail.
struct gain_compiler_transfer_overflow_test_t : gain_compiler_synthetic_curve_test_t,
                                                WithParamInterface<target_failure_case_t>
{
    auto SetUp() -> void override
    {
        // compile once, so the failing run has published data it could damage
        ASSERT_TRUE(compile(interpretation_t::gain));
        evaluator = GetParam().evaluator;
    }
};

TEST_P(gain_compiler_transfer_overflow_test_t, reports_part_and_coordinate)
{
    EXPECT_EQ(compile(interpretation_t::gain), (sut_t::result_t{std::unexpected{error_t{.detail = GetParam().error}}}));
}

TEST_P(gain_compiler_transfer_overflow_test_t, preserves_published_gain_and_recovers)
{
    auto const published = gain;

    ASSERT_FALSE(compile(interpretation_t::gain));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(interpretation_t::gain));
    EXPECT_EQ(gain, published);
}

auto transfer_overflow_cases() -> std::vector<target_failure_case_t>
{
    using fixture_t = gain_compiler_synthetic_curve_test_t;
    auto const transfer_error = [](target::curve_target_error_reason_t reason, scalar_t coordinate) {
        return target::curve_target_error_t<scalar_t>{
            .reason = reason, .operation = target::curve_target_operation_t::transfer_jet, .coordinate = coordinate};
    };
    auto const primal = target::curve_target_error_reason_t::primal_not_finite;
    auto const tangent = target::curve_target_error_reason_t::tangent_not_finite;
    auto const end = fixture_t::domain_end;
    auto const middle = fixture_t::midpoint;

    // a wrong gain at a residual node forces the first interval to be bisected
    auto const child_defect = [](scalar_t midpoint) {
        return synthetic_evaluator_t{.scalar_defect_input = fixture_t::residual_node(),
            .scalar_defect = 2.0,
            .tangent_defect_input = midpoint,
            .tangent_defect = max_value};
    };

    return {
        // about 1.26e306, which overflows between the midpoint and the end of the domain
        {"constant_at_right_endpoint", {.intercept = 1.8 * (max_value / end)}, transfer_error(primal, end)},
        {"constant_at_seed_midpoint", {.intercept = 1.5 * (max_value / middle)}, transfer_error(primal, middle)},
        {"tangent_at_seed_midpoint", {.tangent_defect_input = middle, .tangent_defect = max_value},
            transfer_error(tangent, middle)},
        {"negative_tangent_at_right_endpoint", {.tangent_defect_input = end, .tangent_defect = -max_value},
            transfer_error(tangent, end)},
        // the interval [0, 8] has already been seeded
        {"tangent_after_first_interval", {.tangent_defect_input = 132.0, .tangent_defect = max_value, .knots = {8.0}},
            transfer_error(tangent, 132.0)},
        {"tangent_at_left_child_midpoint", child_defect(64.0), transfer_error(tangent, 64.0)},
        {"tangent_at_right_child_midpoint", child_defect(192.0), transfer_error(tangent, 192.0)},
    };
}
INSTANTIATE_TEST_SUITE_P(samples, gain_compiler_transfer_overflow_test_t, ValuesIn(transfer_overflow_cases()),
    test_name_generator_t<target_failure_case_t>{});

// the defects that forced bisection above do not prevent compilation by themselves
TEST_F(gain_compiler_synthetic_curve_test_t, wrong_gain_at_residual_node_is_refined)
{
    evaluator.scalar_defect_input = residual_node();
    evaluator.scalar_defect = 2.0;
    EXPECT_TRUE(compile(interpretation_t::gain));
}

// Reaches weighted-error overflow through the production compiler with a synthetic curve.
//
// The curve is a gentle line except at one residual node, where its gain is finite but close to the scalar limit. The
// seed intervals' endpoints and midpoints miss that node, so the transfer samples, the Hermite cubic, and the packed
// segment stay ordinary, and shaped-output validation accepts the finite positive spike. The metric error at the node
// is finite, but the knots keep the interval near the origin, where the production weight 1/(x + 1/2) exceeds one, so
// the weighted error overflows. The spike rises and falls, so it breaks the invariant that a curve never decreases.
struct gain_compiler_weighted_overflow_test_t : gain_compiler_synthetic_curve_test_t
{
    using residual_error_t = spline::residual_error_t<scalar_t, x_t>;

    static constexpr auto spike = scalar_t{0.9} * max_value;

    // places the defect at the first residual node of [left, right], as the estimator rounds it
    static auto spiked_evaluator(std::vector<scalar_t> knots, x_t left, x_t right) -> synthetic_evaluator_t
    {
        auto const width = from_fixed<scalar_t>(right - left);
        auto result = synthetic_evaluator_t{};
        result.knots = std::move(knots);
        result.scalar_defect_input
            = from_fixed<scalar_t>(left + to_fixed<x_t>(spline_policy_t::node_generator_t{}()[0] * width));
        result.scalar_defect = spike;
        return result;
    }

    static auto overflow(x_t left, x_t right) -> residual_error_t
    {
        return {
            .reason = spline::residual_error_reason_t::weighted_error_not_finite,
            .left = left,
            .right = right,
            .sample = left + ((right - left) >> 1),
            .value = inf_value,
        };
    }

    auto expect_overflow_preserves_published_gain_and_recovers(synthetic_evaluator_t const& spiked, x_t left, x_t right)
        -> void
    {
        ASSERT_TRUE(compile(interpretation_t::gain));
        auto const published = gain;

        evaluator = spiked;
        EXPECT_EQ(compile(interpretation_t::gain),
            (sut_t::result_t{std::unexpected{error_t{.detail = overflow(left, right)}}}));
        EXPECT_EQ(gain, published);

        evaluator = {};
        EXPECT_TRUE(compile(interpretation_t::gain));
        EXPECT_EQ(gain, published);
    }
};

TEST_F(gain_compiler_weighted_overflow_test_t, first_seed_interval)
{
    auto const right = to_fixed<x_t>(scalar_t{0.25});
    expect_overflow_preserves_published_gain_and_recovers(spiked_evaluator({0.25}, x_t{0}, right), x_t{0}, right);
}

// the interval [0, 1/8] has already been seeded
TEST_F(gain_compiler_weighted_overflow_test_t, second_seed_interval)
{
    auto const left = to_fixed<x_t>(scalar_t{0.125});
    auto const right = to_fixed<x_t>(scalar_t{0.375});
    expect_overflow_preserves_published_gain_and_recovers(spiked_evaluator({0.125, 0.375}, left, right), left, right);
}

// The sensitivity target's residual gain is the antiderivative's mean, which integrates the one-point spike away, so
// the same curve compiles.
TEST_F(gain_compiler_weighted_overflow_test_t, sensitivity_integrates_spike_away)
{
    evaluator = spiked_evaluator({0.25}, x_t{0}, to_fixed<x_t>(scalar_t{0.25}));
    EXPECT_TRUE(compile(interpretation_t::sensitivity));
}

// Shaped-output validation rejects a nonfinite gain before the target can. Omitting it leaves the target as the first
// to notice.
struct gain_compiler_target_gain_failure_test_t : gain_compiler_unvalidated_curve_test_t, WithParamInterface<scalar_t>
{};

TEST_P(gain_compiler_target_gain_failure_test_t, preserves_published_gain_and_recovers)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::gain);
    ASSERT_TRUE(unvalidated_sut(gain, curves));
    auto const published = gain;

    evaluator.scalar_defect_input = GetParam();
    evaluator.scalar_defect = inf_value;
    auto const expected = error_t{.detail = target::curve_target_error_t<scalar_t>{
                                      .reason = target::curve_target_error_reason_t::primal_not_finite,
                                      .operation = target::curve_target_operation_t::gain,
                                      .coordinate = GetParam(),
                                  }};
    EXPECT_EQ(unvalidated_sut(gain, curves), (unvalidated_sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(unvalidated_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

INSTANTIATE_TEST_SUITE_P(origin_and_residual_node, gain_compiler_target_gain_failure_test_t,
    Values(scalar_t{0}, gain_compiler_synthetic_curve_test_t::residual_node()));

TEST_F(gain_compiler_session_test_t, transfer_overflow_sends_nothing_and_corrected_curve_applies)
{
    std::get<0>(profile.curves.configs).interpretation.value(interpretation_t::gain);
    evaluator.intercept = 1.8 * (max_value / domain_end);

    expect_failure_then_recovery(make_session(sut),
        target::curve_target_error_t<scalar_t>{
            .reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = domain_end,
        });
}

TEST_F(gain_compiler_session_test_t, weighted_overflow_sends_nothing_and_corrected_curve_applies)
{
    using fixture_t = gain_compiler_weighted_overflow_test_t;
    std::get<0>(profile.curves.configs).interpretation.value(interpretation_t::gain);
    auto const right = to_fixed<x_t>(scalar_t{0.25});
    evaluator = fixture_t::spiked_evaluator({0.25}, x_t{0}, right);

    expect_failure_then_recovery(make_session(sut), fixture_t::overflow(x_t{0}, right));
}

// Compiles a sensitivity target whose mean is finite but overflows when multiplied by x. The antiderivative and its
// cache are real. Only the cached total is chosen by hand, because whether production quadrature lands on it depends on
// how its rule rounds.
struct gain_compiler_sensitivity_transfer_overflow_test_t : gain_compiler_synthetic_curve_test_t
{
    struct unit_integrand_t
    {
        auto operator()(scalar_t) const -> scalar_t { return scalar_t{1}; }
    };

    using antiderivative_t = antiderivative_factory_t::antiderivative_t<unit_integrand_t>;

    static constexpr auto knot = scalar_t{3};

    struct cached_target_builder_t
    {
        using result_t
            = target::sensitivity_curve_target_result_t<target::sensitivity_curve_target_t<antiderivative_t>>;

        scalar_t const* total_at_knot;

        auto operator()(auto const&, scalar_t end, std::vector<scalar_t> const&) const -> result_t
        {
            return {
                .target = {antiderivative_t{antiderivative_t::integral_t{unit_integrand_t{}, {}},
                    antiderivative_t::cache_t{{0.0, knot, end}, {0.0, *total_at_knot, *total_at_knot + (end - knot)}}}},
                .achieved_error = {},
                .max_error = {},
            };
        }
    };

    using cached_sut_t = gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<synthetic_curve_builder_t>,
            point_builder_t, target::gain_curve_target_builder_t, cached_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;

    scalar_t total_at_knot = knot;
    cached_sut_t const cached_sut{
        .build_target = {
            .build_curve = sut.build_target.build_curve,
            .build_critical_points = sut.build_target.build_critical_points,
            .build_gain_target = sut.build_target.build_gain_target,
            .build_sensitivity_target = {.total_at_knot = &total_at_knot},
        },
        .fit_gain = sut.fit_gain,
    };
};

TEST_F(gain_compiler_sensitivity_transfer_overflow_test_t, preserves_published_gain_and_recovers)
{
    evaluator.knots = {knot};
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    ASSERT_TRUE(cached_sut(gain, curves));
    auto const published = gain;

    total_at_knot = max_value;
    auto const expected = error_t{.detail = target::curve_target_error_t<scalar_t>{
                                      .reason = target::curve_target_error_reason_t::primal_not_finite,
                                      .operation = target::curve_target_operation_t::transfer_jet,
                                      .coordinate = knot,
                                  }};
    EXPECT_EQ(cached_sut(gain, curves), (cached_sut_t::result_t{std::unexpected{expected}}));
    EXPECT_EQ(gain, published);

    total_at_knot = knot;
    EXPECT_TRUE(cached_sut(gain, curves));
    EXPECT_EQ(gain, published);
}

struct polynomial_failure_case_t
{
    char const* name;
    interpretation_t interpretation;
    synthetic_evaluator_t evaluator;
    spline::segment_polynomial_error_t<scalar_t, gain_compiler_synthetic_curve_test_t::x_t> error;
};

// Every transfer sample of these curves is finite. Only the arithmetic that fits a cubic to them fails.
struct gain_compiler_polynomial_overflow_test_t : gain_compiler_synthetic_curve_test_t,
                                                  WithParamInterface<polynomial_failure_case_t>
{};

TEST_P(gain_compiler_polynomial_overflow_test_t, preserves_published_gain_and_recovers)
{
    ASSERT_TRUE(compile(GetParam().interpretation));
    auto const published = gain;

    evaluator = GetParam().evaluator;
    EXPECT_EQ(
        compile(GetParam().interpretation), (sut_t::result_t{std::unexpected{error_t{.detail = GetParam().error}}}));
    EXPECT_EQ(gain, published);

    evaluator = {};
    EXPECT_TRUE(compile(GetParam().interpretation));
    EXPECT_EQ(gain, published);
}

auto polynomial_overflow_cases() -> std::vector<polynomial_failure_case_t>
{
    using fixture_t = gain_compiler_synthetic_curve_test_t;
    using x_t = fixture_t::x_t;
    using enum spline::segment_polynomial_error_reason_t;
    auto const gain = interpretation_t::gain;
    auto const sensitivity = interpretation_t::sensitivity;
    auto const end = fixture_t::spline_policy_t::domain_end_fixed;

    // The transfer rises to half of the largest scalar. Tripling that rise overflows, although the line is exact.
    auto const line = synthetic_evaluator_t{.intercept = max_value / (2 * fixture_t::domain_end)};
    auto line_with_knot = line;
    line_with_knot.knots = {8.0};

    // The knot's slope is small enough for the interval [0, 8], but not for the much wider one that follows it.
    auto const steep_knot = scalar_t{max_value / 128};

    return {
        {"gain_line", gain, line, {normalized_coefficient_not_finite, 2, x_t{0}, end}},
        {"sensitivity_line", sensitivity, line, {normalized_coefficient_not_finite, 2, x_t{0}, end}},
        {"gain_line_after_first_interval", gain, line_with_knot, {normalized_coefficient_not_finite, 2, x_t{8}, end}},
        {"sensitivity_line_after_first_interval", sensitivity, line_with_knot,
            {normalized_coefficient_not_finite, 2, x_t{8}, end}},
        {"gain_left_tangent", gain, {.tangent_defect_input = 8.0, .tangent_defect = steep_knot / 8, .knots = {8.0}},
            {left_tangent_not_finite, std::nullopt, x_t{8}, end}},
        {"sensitivity_left_tangent", sensitivity,
            {.scalar_defect_input = 8.0, .scalar_defect = steep_knot, .knots = {8.0}},
            {left_tangent_not_finite, std::nullopt, x_t{8}, end}},
        // The whole domain does not use its midpoint's slope. A wrong gain at a residual node forces it to be bisected.
        {"gain_right_tangent_of_left_child", gain,
            {.scalar_defect_input = fixture_t::residual_node(),
                .scalar_defect = 2.0,
                .tangent_defect_input = fixture_t::midpoint,
                .tangent_defect = max_value / 1024},
            {right_tangent_not_finite, std::nullopt, x_t{0}, end >> 1}},
    };
}
INSTANTIATE_TEST_SUITE_P(stages, gain_compiler_polynomial_overflow_test_t, ValuesIn(polynomial_overflow_cases()),
    test_name_generator_t<polynomial_failure_case_t>{});

TEST_F(gain_compiler_session_test_t, polynomial_overflow_sends_nothing_and_corrected_curve_applies)
{
    evaluator.intercept = max_value / (2 * domain_end);

    expect_failure_then_recovery(make_session(sut),
        spline::segment_polynomial_error_t<scalar_t, x_t>{
            .reason = spline::segment_polynomial_error_reason_t::normalized_coefficient_not_finite,
            .degree = 2,
            .left = x_t{0},
            .right = spline_policy_t::domain_end_fixed,
        });
}

// Compiles real curves that are steep enough near the domain end to overflow the cubic fitted to them. The curve is
// injected so that a test can choose its knots as well as its parameters. Shaping, quadrature, and spline construction
// are the production ones.
struct gain_compiler_steep_curve_test_t : gain_compiler_synthetic_curve_test_t
{
    using expm1_t = curves::expm1_t<scalar_t>;
    using reversed_hyperbola_t = curves::reversed_hyperbola_t<scalar_t>;
    using polynomial_error_t = spline::segment_polynomial_error_t<scalar_t, x_t>;
    using polynomial_reason_t = spline::segment_polynomial_error_reason_t;

    template <typename curve_t> struct knotted_curve_t
    {
        using scalar_t = construction::scalar_t;

        curve_t curve;
        std::vector<scalar_t> knots;

        auto operator()(scalar_t x) const -> scalar_t { return curve(x); }
        auto operator()(jet_t x) const -> jet_t { return curve(x); }
        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return curve.input_domain(); }
        auto critical_points() const -> std::vector<scalar_t> { return knots; }
    };

    template <typename curve_t> struct knotted_curve_builder_t
    {
        using error_t = common_output_builder_t::error_t;

        knotted_curve_t<curve_t> curve;
        common_output_builder_t shape_curve{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};

        auto operator()(auto const&, model::common_curve_config_t const& config, scalar_t domain_end) const
        {
            return shape_curve(shaping::curve_evaluator_t{curve}, config, domain_end);
        }
    };

    template <typename curve_t>
    using curve_sut_t = gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<knotted_curve_builder_t<curve_t>>,
            point_builder_t, target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;

    template <typename curve_t>
    auto expect_failure(interpretation_t interpretation, curve_t const& curve, std::vector<scalar_t> const& knots,
        polynomial_error_t const& error) -> void
    {
        ASSERT_TRUE(compile(interpretation));
        auto const published = gain;

        auto const curve_sut = curve_sut_t<curve_t>{
            .build_target = {
                .build_curve = {
                    .admit_curves = {},
                    .create_curve = {},
                    .shape_input = {},
                    .shape_curve = {.curve = {.curve = curve, .knots = knots}},
                },
                .build_critical_points = sut.build_target.build_critical_points,
                .build_gain_target = sut.build_target.build_gain_target,
                .build_sensitivity_target = sut.build_target.build_sensitivity_target,
            },
            .fit_gain = sut.fit_gain,
        };
        EXPECT_EQ(curve_sut(gain, curves),
            (typename curve_sut_t<curve_t>::result_t{std::unexpected{error_t{.detail = error}}}));
        EXPECT_EQ(gain, published);
    }

    static constexpr auto right_tangent_over_domain = polynomial_error_t{
        .reason = polynomial_reason_t::right_tangent_not_finite,
        .degree = std::nullopt,
        .left = x_t{0},
        .right = spline_policy_t::domain_end_fixed,
    };

    // The gain pole is this far past the end of the domain, and the knot is this far before it in both interpretations.
    // The last interval is then narrower than any that optional refinement would create.
    static constexpr auto pole_distance_fixed = x_t{1} >> 18;
    static constexpr auto last_interval = polynomial_error_t{
        .reason = polynomial_reason_t::local_coefficient_not_finite,
        .degree = 3,
        .left = spline_policy_t::domain_end_fixed - pole_distance_fixed,
        .right = spline_policy_t::domain_end_fixed,
    };
    static_assert(pole_distance_fixed < spline_policy_t::subdivision_geometry_classifier_t::min_width);

    // Quadrature cannot resolve a sensitivity whose pole is as close as the gain's. It would reject the curve before
    // any interval is built, so this pole is farther away. The last interval is the same.
    static constexpr auto sensitivity_pole_distance_fixed = x_t{1} >> 8;

    auto expect_narrow_hyperbola_failure(interpretation_t interpretation, x_t pole_distance, scalar_t numerator) -> void
    {
        expect_failure(interpretation,
            reversed_hyperbola_t::construct(
                {.pole_speed = domain_end + from_fixed<scalar_t>(pole_distance), .numerator = numerator})
                .value(),
            {domain_end - from_fixed<scalar_t>(pole_distance_fixed)}, last_interval);
    }
};

// the scaled slope exceeds the largest scalar by about 40%, which is far more than exp can be wrong by
TEST_F(gain_compiler_steep_curve_test_t, expm1_gain_overflows_scaled_tangent)
{
    expect_failure(
        interpretation_t::gain, expm1_t::construct({.speed_scale = 0.3667}).value(), {}, right_tangent_over_domain);
}

TEST_F(gain_compiler_steep_curve_test_t, reversed_hyperbola_gain_overflows_scaled_tangent)
{
    expect_failure(interpretation_t::gain,
        reversed_hyperbola_t::construct({.pole_speed = domain_end + 1, .numerator = max_value / 1024}).value(), {},
        right_tangent_over_domain);
}

// As a sensitivity, the same curve needs a larger numerator. Quadrature still integrates it to a finite transfer.
TEST_F(gain_compiler_steep_curve_test_t, reversed_hyperbola_sensitivity_overflows_scaled_tangent)
{
    expect_failure(interpretation_t::sensitivity,
        reversed_hyperbola_t::construct({.pole_speed = domain_end + 1, .numerator = max_value / 128}).value(), {},
        right_tangent_over_domain);
}

TEST_F(gain_compiler_steep_curve_test_t, reversed_hyperbola_gain_overflows_local_coefficient)
{
    expect_narrow_hyperbola_failure(interpretation_t::gain, pole_distance_fixed, std::ldexp(max_value, -64));
}

TEST_F(gain_compiler_steep_curve_test_t, reversed_hyperbola_sensitivity_overflows_local_coefficient)
{
    expect_narrow_hyperbola_failure(
        interpretation_t::sensitivity, sensitivity_pole_distance_fixed, std::ldexp(max_value, -19));
}

// A large gain whose transfer is still finite fails later, as an encoding outcome rather than a target failure.
TEST_F(gain_compiler_synthetic_curve_test_t, finite_transfer_beyond_encoding_range_remains_a_spline_error)
{
    evaluator.intercept = 1e100;

    auto const result = compile(interpretation_t::gain);
    ASSERT_FALSE(result);
    EXPECT_TRUE(std::holds_alternative<spline::spline_construction_error_t<x_t>>(result.error().detail));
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
