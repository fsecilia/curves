// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/curves/curve_interpretation.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/compiler.hpp>
#include <crv/pipeline/configuration/construction/config_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler_test_fixture.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/pipeline/configuration/construction/output_transform_builder.hpp>
#include <crv/pipeline/control/session.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/ui/qt/session_model.hpp>
#include <cerrno>
#include <limits>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

struct admission_case_t
{
    curves::curve_interpretation_t interpretation;
    float_t invalid_point;
    shaping::critical_point_error_reason_t reason;
};

admission_case_t const admission_cases[] = {
    {curves::curve_interpretation_t::gain, std::numeric_limits<float_t>::quiet_NaN(),
        shaping::critical_point_error_reason_t::nan},
    {curves::curve_interpretation_t::gain, std::numeric_limits<float_t>::infinity(),
        shaping::critical_point_error_reason_t::positive_infinity},
    {curves::curve_interpretation_t::gain, -std::numeric_limits<float_t>::infinity(),
        shaping::critical_point_error_reason_t::negative_infinity},
    {curves::curve_interpretation_t::sensitivity, std::numeric_limits<float_t>::quiet_NaN(),
        shaping::critical_point_error_reason_t::nan},
    {curves::curve_interpretation_t::sensitivity, std::numeric_limits<float_t>::infinity(),
        shaping::critical_point_error_reason_t::positive_infinity},
    {curves::curve_interpretation_t::sensitivity, -std::numeric_limits<float_t>::infinity(),
        shaping::critical_point_error_reason_t::negative_infinity},
};

// connects a mocked curve builder and mocked targets to the real target builder, gain compiler, configuration compiler,
// and session
struct gain_compiler_integration_fixture_t : test::gain_compiler_fixture_t
{
    using spline_result_t = std::expected<spline_report_t, spline_error_t>;
    using points_builder_t
        = model::construction::critical_point_builder_t<scalar_t, quadrature::rules::gauss_kronrod_t<scalar_t>>;
    using interpretation_t = curves::curve_interpretation_t;

    struct curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    struct built_curve_t
    {
        curve_t curve;
        interpretation_t interpretation;
    };

    struct mock_curve_builder_t
    {
        virtual ~mock_curve_builder_t() = default;
        MOCK_METHOD(built_curve_t, call, (model::curves_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_curve_builder_t> mock_curve_builder;

    struct curve_builder_t
    {
        using admission_error_t = gain_compiler_integration_fixture_t::admission_error_t;
        using curve_error_t = gain_compiler_integration_fixture_t::curve_error_t;
        using input_shaping_error_t = gain_compiler_integration_fixture_t::input_shaping_error_t;
        using shaping_error_t = gain_compiler_integration_fixture_t::shaping_error_t;
        using error_t = std::variant<admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;
        mock_curve_builder_t* mock;

        auto operator()(model::curves_t const& curves, scalar_t domain_end, auto&& consume, auto&&) const
        {
            auto built = mock->call(curves, domain_end);
            return consume(std::move(built.curve), built.interpretation);
        }
    };

    struct target_result_t
    {
        target_t target{};
        scalar_t achieved_error{};
        scalar_t max_error{};
        bool refinement_limited = false;
        std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error{};
    };

    struct mock_gain_target_builder_t
    {
        virtual ~mock_gain_target_builder_t() = default;
        MOCK_METHOD(target_t, call, (curve_t), (const));
    };
    StrictMock<mock_gain_target_builder_t> mock_gain_target_builder;

    struct gain_target_builder_t
    {
        mock_gain_target_builder_t* mock;
        auto operator()(curve_t curve) const -> target_t { return mock->call(std::move(curve)); }
    };

    struct mock_sensitivity_target_builder_t
    {
        virtual ~mock_sensitivity_target_builder_t() = default;
        MOCK_METHOD(target_result_t, call, (curve_t, scalar_t, std::vector<scalar_t> const&), (const));
    };
    StrictMock<mock_sensitivity_target_builder_t> mock_sensitivity_target_builder;

    struct sensitivity_target_builder_t
    {
        mock_sensitivity_target_builder_t* mock;
        auto operator()(curve_t curve, scalar_t domain_end, std::vector<scalar_t> const& points) const
            -> target_result_t
        {
            return mock->call(std::move(curve), domain_end, points);
        }
    };

    struct mock_spline_factory_t
    {
        virtual ~mock_spline_factory_t() = default;
        MOCK_METHOD(spline_result_t, call, (pipeline_t::gain_t&, target_t, scalar_t, std::vector<x_t> const&), (const));
    };
    StrictMock<mock_spline_factory_t> mock_spline_factory;

    struct spline_factory_t
    {
        mock_spline_factory_t* mock;
        auto operator()(pipeline_t::gain_t& gain, target_t target, scalar_t tolerance, std::vector<x_t> points) const
            -> spline_result_t
        {
            return mock->call(gain, std::move(target), tolerance, points);
        }
    };

    using target_builder_t = model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t,
        points_builder_t, gain_target_builder_t, sensitivity_target_builder_t>;
    using gain_compiler_t = construction::gain_compiler_t<spline_policy_t, target_builder_t,
        construction::gain_fitter_t<spline_policy_t, spline_factory_t>>;
    using gain_error_t = gain_compiler_t::error_t;
    using authored_validator_t = construction::authored_validator_t<half_life_builder_t>;
    using output_transform_builder_t
        = construction::output_transform_builder_t<pipeline::output_transform_t<pipeline_t::gain_t::y_t>>;
    using config_builder_t
        = construction::config_builder_t<velocity_scale_builder_t, half_life_builder_t, output_transform_builder_t>;

    struct mock_runtime_validator_t
    {
        virtual ~mock_runtime_validator_t() = default;
        MOCK_METHOD(
            pipeline_t::validation_result_t, call, (pipeline_t::config_t const&, pipeline_t::gain_t const&), (const));
    };
    StrictMock<mock_runtime_validator_t> mock_runtime_validator;

    struct runtime_validator_t
    {
        using result_t = pipeline_t::validation_result_t;
        mock_runtime_validator_t* mock;
        auto operator()(pipeline_t::config_t const& config, pipeline_t::gain_t const& gain) const -> result_t
        {
            return mock->call(config, gain);
        }
    };

    using configuration_compiler_t
        = construction::compiler_t<authored_validator_t, config_builder_t, gain_compiler_t, runtime_validator_t>;
    using configuration_error_t = configuration_compiler_t::error_t;
    static_assert(std::same_as<configuration_error_t, configuration::compiler_t::error_t>);
    using attachment_id_t = control::attachment_id_t;
    using devices_result_t = std::expected<std::vector<control::attachment_t>, control::error_t>;
    using apply_result_t = std::expected<void, control::error_t>;
    using bypass_result_t = std::expected<void, control::error_t>;

    struct mock_client_t
    {
        virtual ~mock_client_t() = default;
        MOCK_METHOD(devices_result_t, devices, (), (const));
        MOCK_METHOD(apply_result_t, apply, (attachment_id_t, runtime_t const&), (const));
        MOCK_METHOD(bypass_result_t, bypass, (attachment_id_t), (const));
    };
    StrictMock<mock_client_t> mock_client;

    struct client_t
    {
        using devices_result_t = gain_compiler_integration_fixture_t::devices_result_t;
        using apply_result_t = gain_compiler_integration_fixture_t::apply_result_t;
        using bypass_result_t = gain_compiler_integration_fixture_t::bypass_result_t;
        using open_result_t = std::expected<client_t, control::error_t>;
        mock_client_t* mock;
        auto devices() const -> devices_result_t { return mock->devices(); }
        auto apply(attachment_id_t attachment, runtime_t const& runtime) const -> apply_result_t
        {
            return mock->apply(attachment, runtime);
        }
        auto bypass(attachment_id_t attachment) const -> bypass_result_t { return mock->bypass(attachment); }
    };

    using session_t = control::generic::session_t<configuration_compiler_t, client_t>;
    using session_model_t = qt::generic::session_model_t<session_t>;

    interpretation_t interpretation = interpretation_t::sensitivity;
    gain_compiler_t compile_gain{
        .build_target = {
            .build_curve = {&mock_curve_builder},
            .build_critical_points = {},
            .build_gain_target = {&mock_gain_target_builder},
            .build_sensitivity_target = {&mock_sensitivity_target_builder},
        },
        .fit_gain = {.build_spline = {&mock_spline_factory}},
    };
    configuration_compiler_t compile_config{
        .validate_authored = authored_validator_t{half_life_builder_t{}},
        .build_config
        = config_builder_t{velocity_scale_builder_t{}, half_life_builder_t{}, output_transform_builder_t{}},
        .compile_gain = compile_gain,
        .validate_runtime = runtime_validator_t{&mock_runtime_validator},
    };
    session_model_t sut{session_t{compile_config, client_t{&mock_client}}};
    model::device_t device;
    model::profile_t profile;
    static constexpr auto attachment = attachment_id_t{17};

    // describes a built curve with the interpretation under test
    auto built_curve(std::vector<scalar_t> points = {}) const -> built_curve_t
    {
        return {.curve = {.points = std::move(points)}, .interpretation = interpretation};
    }

    auto configure(interpretation_t interpretation) -> void
    {
        device.dpi.value(1000);
        this->interpretation = interpretation;
    }

    auto select_attachment() -> void
    {
        EXPECT_CALL(mock_client, devices)
            .WillOnce(Return(std::vector<control::attachment_t>{{.id = attachment, .sysname = "input17"}}));
        ASSERT_TRUE(sut.refresh());
        ASSERT_TRUE(sut.has_selected_attachment());
    }
};

struct gain_compiler_integration_test_t : gain_compiler_integration_fixture_t, WithParamInterface<admission_case_t>
{
    auto SetUp() -> void override { configure(GetParam().interpretation); }

    auto expect_invalid_points() -> void
    {
        auto const points = std::vector<scalar_t>{7, -1, GetParam().invalid_point, 3};
        EXPECT_CALL(mock_curve_builder, call(_, scalar_t{spline_policy_t::domain_end}))
            .WillOnce(Return(built_curve(points)));
    }

    auto expected_error() const -> gain_error_t
    {
        return {.detail = shaping::critical_point_error_t{
                    .reason = GetParam().reason, .origin = shaping::critical_point_origin_t::curve, .index = 2}};
    }
};

TEST_P(gain_compiler_integration_test_t, real_admission_rejects_before_target_construction)
{
    expect_invalid_points();

    EXPECT_EQ(compile_gain(gain, curves), (gain_compiler_t::result_t{std::unexpected{expected_error()}}));
}

TEST_P(gain_compiler_integration_test_t, pre_target_failure_leaves_destination_unchanged)
{
    gain.extend_final_tangent.y0 = pipeline_t::gain_t::y_t{1};
    auto const before = gain;
    expect_invalid_points();

    ASSERT_FALSE(compile_gain(gain, curves));
    EXPECT_EQ(gain, before);
}

TEST_P(gain_compiler_integration_test_t, configuration_compilation_preserves_diagnostic_without_runtime_validation)
{
    expect_invalid_points();

    auto const result = compile_config(device, profile);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), configuration_error_t{expected_error()});
}

TEST_P(gain_compiler_integration_test_t, session_model_preserves_diagnostic_without_client_apply)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_invalid_points();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{expected_error()}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_P(gain_compiler_integration_test_t, failed_admission_does_not_prevent_independent_bypass)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_invalid_points();
    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_CALL(mock_client, bypass(attachment)).WillOnce(Return(bypass_result_t{}));

    EXPECT_EQ(sut.bypass(), bypass_result_t{});
}

INSTANTIATE_TEST_SUITE_P(points, gain_compiler_integration_test_t, ValuesIn(admission_cases));

struct gain_compiler_evaluation_integration_test_t : gain_compiler_integration_fixture_t,
                                                     WithParamInterface<curves::curve_interpretation_t>
{
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    static constexpr auto failure = evaluation_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = 2.5,
    };

    auto SetUp() -> void override { configure(GetParam()); }

    auto expect_target() -> void
    {
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
        if (GetParam() == curves::curve_interpretation_t::gain)
        {
            EXPECT_CALL(mock_gain_target_builder, call).WillOnce(Return(target_t{}));
        }
        else EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
    }

    auto expect_evaluation_failure() -> void
    {
        expect_target();
        EXPECT_CALL(mock_spline_factory, call).WillOnce(throw_diagnostic_t{failure});
    }
};

TEST_P(gain_compiler_evaluation_integration_test_t, session_model_preserves_diagnostic_without_client_apply)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_evaluation_failure();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{gain_error_t{.detail = failure}}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_P(gain_compiler_evaluation_integration_test_t, later_apply_succeeds_after_failure)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    auto sequence = InSequence{};
    expect_evaluation_failure();
    expect_target();
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(spline_result_t{}));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_TRUE(sut.apply(device, profile));
}

// a limited spline is applied, and its report survives only if everything after it succeeds
TEST_P(gain_compiler_evaluation_integration_test_t, session_model_returns_report_of_applied_curve)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_target();
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    EXPECT_EQ(sut.apply(device, profile), (session_t::apply_result_t{quality_report_t{.spline = limited_report()}}));
}

TEST_P(gain_compiler_evaluation_integration_test_t, runtime_rejection_replaces_report_without_client_apply)
{
    auto const rejection
        = pipeline_t::validation_result_t{.error = pipeline::runtime_config_validation_error_t::spline_tangent};
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_target();
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(rejection));

    EXPECT_EQ(sut.apply(device, profile),
        (session_t::apply_result_t{std::unexpected{session_t::apply_error_t{configuration_error_t{rejection}}}}));
}

TEST_P(gain_compiler_evaluation_integration_test_t, client_failure_replaces_report)
{
    auto const failure = control::error_t{.code = control::error_code_t::apply_rejected, .native_error = EINVAL};
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_target();
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(std::unexpected{failure}));

    EXPECT_EQ(
        sut.apply(device, profile), (session_t::apply_result_t{std::unexpected{session_t::apply_error_t{failure}}}));
}

struct gain_compiler_partition_integration_test_t : gain_compiler_integration_fixture_t
{
    static constexpr auto failure = quadrature::partition_error_t<scalar_t>{
        .reason = quadrature::partition_error_reason_t::critical_point_outside_domain,
        .index = 1,
        .coordinate = 300.0,
    };

    auto SetUp() -> void override { configure(curves::curve_interpretation_t::sensitivity); }

    auto expect_partition_failure() -> void
    {
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
        EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(throw_diagnostic_t{failure});
    }
};

TEST_F(gain_compiler_partition_integration_test_t, session_model_preserves_diagnostic_without_client_apply)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_partition_failure();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{gain_error_t{.detail = failure}}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_F(gain_compiler_partition_integration_test_t, later_apply_succeeds_after_failure)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    auto sequence = InSequence{};
    expect_partition_failure();
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(spline_result_t{}));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_TRUE(sut.apply(device, profile));
}

struct gain_compiler_rule_integration_test_t : gain_compiler_integration_fixture_t
{
    static constexpr auto failure = quadrature::rule_error_t<scalar_t>{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::estimate,
        .left = 1.5,
        .right = 2.5,
    };

    auto SetUp() -> void override { configure(curves::curve_interpretation_t::sensitivity); }

    auto expect_rule_failure() -> void
    {
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
        EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(throw_diagnostic_t{failure});
    }
};

TEST_F(gain_compiler_rule_integration_test_t, session_model_preserves_diagnostic_without_client_apply)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_rule_failure();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{gain_error_t{.detail = failure}}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_F(gain_compiler_rule_integration_test_t, later_apply_succeeds_after_failure)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    auto sequence = InSequence{};
    expect_rule_failure();
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(spline_result_t{}));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_TRUE(sut.apply(device, profile));
}

struct gain_compiler_adaptive_integration_test_t : gain_compiler_integration_fixture_t
{
    static constexpr auto failure = quadrature::adaptive_error_t<scalar_t>{
        .reason = quadrature::adaptive_error_reason_t::area_difference_not_finite,
        .left = 1.5,
        .right = 2.5,
    };

    auto SetUp() -> void override { configure(curves::curve_interpretation_t::sensitivity); }

    auto expect_adaptive_failure() -> void
    {
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
        EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(throw_diagnostic_t{failure});
    }
};

TEST_F(gain_compiler_adaptive_integration_test_t, session_model_preserves_diagnostic_without_client_apply)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    expect_adaptive_failure();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{gain_error_t{.detail = failure}}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_F(gain_compiler_adaptive_integration_test_t, later_apply_succeeds_after_failure)
{
    ASSERT_NO_FATAL_FAILURE(select_attachment());
    auto sequence = InSequence{};
    expect_adaptive_failure();
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve()));
    EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(Return(target_result_t{}));
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(spline_result_t{}));
    EXPECT_CALL(mock_runtime_validator, call).WillOnce(Return(pipeline_t::validation_result_t{}));
    EXPECT_CALL(mock_client, apply(attachment, _)).WillOnce(Return(apply_result_t{}));

    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_TRUE(sut.apply(device, profile));
}

curves::curve_interpretation_t const interpretations[]
    = {curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity};
INSTANTIATE_TEST_SUITE_P(interpretations, gain_compiler_evaluation_integration_test_t, ValuesIn(interpretations));

} // namespace
} // namespace crv::pipeline::configuration::construction
