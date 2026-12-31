// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/pipeline/configuration/construction/gain_compiler_test_fixture.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <exception>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>

namespace crv::pipeline::configuration::construction {
namespace {

using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
using scalar_t = spline_policy_t::scalar_t;
using x_t = spline_policy_t::x_t;

struct gain_compiler_test_t : test::gain_compiler_fixture_t
{
    struct mock_critical_point_builder_t
    {
        virtual ~mock_critical_point_builder_t() = default;
        MOCK_METHOD(critical_points_t, call, (curve_t const&, scalar_t), (const));
    };
    StrictMock<mock_critical_point_builder_t> mock_critical_point_builder;

    struct critical_point_builder_t
    {
        mock_critical_point_builder_t* mock;
        auto operator()(curve_t const& curve, scalar_t domain_end) const -> critical_points_t
        {
            return mock->call(curve, domain_end);
        }
    };

    using sut_t = compiler_t<critical_point_builder_t>;
    sut_t sut = make_compiler(critical_point_builder_t{&mock_critical_point_builder});
};

TEST_F(gain_compiler_test_t, forwards_curve_through_sensitivity_construction)
{
    auto const integration_points = std::vector<scalar_t>{1.25};
    auto const spline_points = std::vector<x_t>{to_fixed<x_t>(1.25)};
    auto sequence = InSequence{};
    EXPECT_CALL(mock_curve_builder, call(Ref(curves), scalar_t{spline_policy_t::domain_end}))
        .WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call(_, scalar_t{spline_policy_t::domain_end}))
        .WillOnce(Return(critical_points_t{integration_points, spline_points}));
    EXPECT_CALL(mock_sensitivity_target_builder, call(_, scalar_t{spline_policy_t::domain_end}, integration_points))
        .WillOnce(Return(target_result_t{}));
    EXPECT_CALL(
        mock_spline_factory, call(Ref(gain), _, scalar_t{spline_policy_t::spline_gain_tolerance}, spline_points))
        .WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{quality_report_t{.spline = limited_report()}}));
}

TEST_F(gain_compiler_test_t, forwards_curve_through_gain_construction)
{
    interpretation = interpretation_t::gain;
    auto const spline_points = std::vector<x_t>{to_fixed<x_t>(1.25)};
    EXPECT_CALL(mock_curve_builder, call(Ref(curves), scalar_t{spline_policy_t::domain_end}))
        .WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call(_, scalar_t{spline_policy_t::domain_end}))
        .WillOnce(Return(critical_points_t{{}, spline_points}));
    EXPECT_CALL(mock_gain_target_builder, call).WillOnce(Return(target_t{}));
    EXPECT_CALL(
        mock_spline_factory, call(Ref(gain), _, scalar_t{spline_policy_t::spline_gain_tolerance}, spline_points))
        .WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{quality_report_t{.spline = limited_report()}}));
}

// the config says otherwise, but the curve builder is what read it
TEST_F(gain_compiler_test_t, interprets_curve_as_its_builder_says)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    interpretation = interpretation_t::gain;
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));
    EXPECT_CALL(mock_gain_target_builder, call).WillOnce(Return(target_t{}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));

    EXPECT_TRUE(sut(gain, curves));
}

// Compilation is best effort, so the spline is still fitted. The compiler reports the error without judging it.
TEST_F(gain_compiler_test_t, limited_integration_is_published_with_its_error)
{
    auto const integration_error = quality_report_t::integration_error_t{.error = 3, .coordinate = 2};
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_sensitivity_target_builder, call)
        .WillOnce(Return(target_result_t{.target = {}, .limited_gain_error = integration_error}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves),
        (sut_t::result_t{quality_report_t{.spline = limited_report(), .integration_error = integration_error}}));
}

TEST_F(gain_compiler_test_t, spline_failure_is_preserved)
{
    auto const failure = spline::spline_construction_error_t<x_t>{
        .reason = spline::spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(std::unexpected{failure}));

    auto const result = sut(gain, curves);

    EXPECT_EQ(std::get<spline::spline_construction_error_t<x_t>>(result.error().detail), failure);
}

// only the sensitivity route integrates
TEST_F(gain_compiler_test_t, quadrature_partition_failure_is_preserved)
{
    auto const failure = quadrature::partition_error_t<scalar_t>{
        .reason = quadrature::partition_error_reason_t::critical_points_not_increasing, .index = 4, .coordinate = 2.5};
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(throw_diagnostic_t{failure});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = failure}}}));
}

// a wrapped failure belongs to whoever wrapped it
TEST_F(gain_compiler_test_t, adaptive_failure_nested_in_unrelated_exception_propagates)
{
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce([](auto const&...) -> target_result_t {
        try
        {
            throw quadrature::adaptive_exception_t<scalar_t>{{
                .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
                .left = 1.5,
                .right = 2.5,
            }};
        }
        catch (quadrature::adaptive_exception_t<scalar_t> const&)
        {
            std::throw_with_nested(std::runtime_error{"unrelated failure"});
        }
    });

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

// every way that the curve builder reports a failure
struct curve_failure_case_t
{
    char const* name;
    test::gain_compiler_fixture_t::curve_builder_result_t result;
    test::gain_compiler_fixture_t::compiler_t<test::gain_compiler_fixture_t::points_builder_t>::error_t::detail_t
        detail;
};

struct gain_compiler_curve_failure_test_t : gain_compiler_test_t, WithParamInterface<curve_failure_case_t>
{
    gain_compiler_curve_failure_test_t() { EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(GetParam().result)); }
};

// the strict mocks also prove that no later stage runs
TEST_P(gain_compiler_curve_failure_test_t, failure_is_preserved)
{
    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = GetParam().detail}}}));
}

TEST_P(gain_compiler_curve_failure_test_t, failure_leaves_destination_unchanged)
{
    gain.extend_final_tangent.y0 = pipeline_t::gain_t::y_t{1};
    auto const before = gain;

    ASSERT_FALSE(sut(gain, curves));
    EXPECT_EQ(gain, before);
}

template <typename error_t> auto curve_failure(char const* name, error_t const& error) -> curve_failure_case_t
{
    return {.name = name, .result = error, .detail = error};
}

curve_failure_case_t const curve_failure_cases[] = {
    curve_failure("admission", model::construction::curve_admission_error_t::unsupported_shaping),
    curve_failure("curve", model::authored_curve_error_t{curves::synchronous_error_t::derived_parameter_not_finite}),
    curve_failure("authored_parameter", model::authored_curve_error_t{curves::authored_parameter_error_t{"gamma"}}),
    curve_failure("shaping", model::construction::common_output_error_t::output_scale_not_finite),
};
INSTANTIATE_TEST_SUITE_P(errors, gain_compiler_curve_failure_test_t, ValuesIn(curve_failure_cases),
    test_name_generator_t<curve_failure_case_t>{});

struct gain_compiler_admission_test_t : gain_compiler_test_t, WithParamInterface<curves::curve_interpretation_t>
{};

TEST_P(gain_compiler_admission_test_t, translates_only_the_critical_point_error)
{
    interpretation = GetParam();
    auto const error = shaping::critical_point_error_t{
        shaping::critical_point_error_reason_t::negative_infinity, shaping::critical_point_origin_t::nested, 3};
    auto sequence = InSequence{};
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_admission_test_t, unrelated_exception_propagates)
{
    interpretation = GetParam();
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));

    try
    {
        static_cast<void>(sut(gain, curves));
        FAIL() << "Expected the unrelated exception";
    }
    catch (std::runtime_error const& error)
    {
        EXPECT_STREQ(error.what(), "unrelated failure");
    }
}

// the production policy proves its domain end valid, so this failure has no compilation error
TEST_P(gain_compiler_admission_test_t, domain_end_error_propagates)
{
    using domain_end_error_t = model::construction::domain_end_error_t<scalar_t>;
    interpretation = GetParam();
    auto const error = domain_end_error_t{
        .reason = model::construction::domain_end_error_reason_t::not_positive, .domain_end = -3.5};
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<domain_end_error_t>(error));
}

curves::curve_interpretation_t const interpretations[]
    = {curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity};
INSTANTIATE_TEST_SUITE_P(interpretations, gain_compiler_admission_test_t, ValuesIn(interpretations));

enum class compilation_stage_t : uint8_t
{
    curve,
    target,
    spline,
};

struct compilation_failure_case_t
{
    curves::curve_interpretation_t interpretation;
    compilation_stage_t stage;
};

compilation_failure_case_t const compilation_failure_cases[] = {
    {curves::curve_interpretation_t::gain, compilation_stage_t::curve},
    {curves::curve_interpretation_t::gain, compilation_stage_t::target},
    {curves::curve_interpretation_t::gain, compilation_stage_t::spline},
    {curves::curve_interpretation_t::sensitivity, compilation_stage_t::curve},
    {curves::curve_interpretation_t::sensitivity, compilation_stage_t::target},
    {curves::curve_interpretation_t::sensitivity, compilation_stage_t::spline},
};

struct gain_compiler_exception_test_t : gain_compiler_test_t, WithParamInterface<compilation_failure_case_t>
{
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    auto SetUp() -> void override { interpretation = GetParam().interpretation; }

    // succeeds through every stage before the failing one, which throws
    template <typename action_t> auto expect_failure(action_t const& action) -> void
    {
        auto const stage = GetParam().stage;
        auto sequence = InSequence{};
        if (stage == compilation_stage_t::curve)
        {
            EXPECT_CALL(mock_curve_builder, call).WillOnce(action);
            return;
        }
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
        EXPECT_CALL(mock_critical_point_builder, call).WillOnce(Return(critical_points_t{}));

        auto const is_gain = interpretation == curves::curve_interpretation_t::gain;
        if (stage == compilation_stage_t::target)
        {
            if (is_gain) EXPECT_CALL(mock_gain_target_builder, call).WillOnce(action);
            else EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(action);
            return;
        }
        if (is_gain) EXPECT_CALL(mock_gain_target_builder, call).WillOnce(Return(target_t{}));
        else EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
        EXPECT_CALL(mock_spline_factory, call).WillOnce(action);
    }
};

TEST_P(gain_compiler_exception_test_t, evaluation_failure_is_translated)
{
    auto const error = evaluation_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nonfinite_derivative,
        .operation = shaping::curve_evaluation_operation_t::output_validation,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, unrelated_exception_propagates)
{
    expect_failure(Throw(std::runtime_error{"unrelated failure"}));

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

// the compiler handles only the precision that it evaluates
TEST_P(gain_compiler_exception_test_t, evaluation_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = shaping::curve_evaluation_diagnostic_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, evaluation_diagnostic_t>);
    auto const error = other_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, quadrature_rule_failure_is_translated)
{
    auto const error = quadrature::rule_error_t<scalar_t>{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::average,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, quadrature_rule_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::rule_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::rule_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::average,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, adaptive_failure_is_translated)
{
    auto const error = quadrature::adaptive_error_t<scalar_t>{
        .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, adaptive_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::adaptive_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::adaptive_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, cache_construction_failure_is_translated)
{
    auto const error = quadrature::antiderivative_cache_error_t<scalar_t>{
        .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, cache_construction_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::antiderivative_cache_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::antiderivative_cache_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, antiderivative_failure_is_translated)
{
    auto const error = quadrature::antiderivative_error_t<scalar_t>{
        .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
        .operation = quadrature::antiderivative_operation_t::mean,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, antiderivative_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::antiderivative_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::antiderivative_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
        .operation = quadrature::antiderivative_operation_t::mean,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, curve_target_failure_is_translated)
{
    auto const error = spline::curve_target_error_t<scalar_t>{
        .reason = spline::curve_target_error_reason_t::tangent_not_finite,
        .operation = spline::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, curve_target_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::curve_target_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::curve_target_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::curve_target_error_reason_t::tangent_not_finite,
        .operation = spline::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_is_translated)
{
    auto const error = spline::segment_polynomial_error_t<scalar_t, x_t>{
        .reason = spline::segment_polynomial_error_reason_t::local_coefficient_not_finite,
        .degree = 3,
        .left = x_t{1},
        .right = x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::segment_polynomial_error_t<float32_t, x_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::segment_polynomial_error_t<scalar_t, x_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::left_tangent_not_finite,
        .degree = std::nullopt,
        .left = x_t{1},
        .right = x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_in_another_fixed_format_propagates)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::segment_polynomial_error_t<scalar_t, other_x_t>;
    static_assert(!std::same_as<other_x_t, x_t>);
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::left_tangent_not_finite,
        .degree = std::nullopt,
        .left = other_x_t{1},
        .right = other_x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_is_translated)
{
    auto const error = spline::residual_error_t<scalar_t, x_t>{
        .reason = spline::residual_error_reason_t::weighted_error_not_finite,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1} + (x_t{1} >> 1),
        .value = std::numeric_limits<scalar_t>::infinity(),
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{std::unexpected{sut_t::error_t{.detail = error}}}));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::residual_error_t<float32_t, x_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::residual_error_t<scalar_t, x_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1},
        .value = -0.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_in_another_fixed_format_propagates)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::residual_error_t<scalar_t, other_x_t>;
    static_assert(!std::same_as<other_x_t, x_t>);
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = other_x_t{1},
        .right = other_x_t{2},
        .sample = other_x_t{1},
        .value = -0.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

INSTANTIATE_TEST_SUITE_P(stages, gain_compiler_exception_test_t, ValuesIn(compilation_failure_cases));

} // namespace
} // namespace crv::pipeline::configuration::construction
