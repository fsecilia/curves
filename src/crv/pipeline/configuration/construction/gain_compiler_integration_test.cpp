// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/compiler.hpp>
#include <crv/pipeline/configuration/construction/config_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler_test_fixture.hpp>
#include <crv/pipeline/configuration/construction/output_transform_builder.hpp>
#include <crv/pipeline/control/session.hpp>
#include <crv/ui/qt/session_model.hpp>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>

namespace crv::pipeline::configuration::construction {
namespace {

struct admission_case_t
{
    model::curve_interpretation_t interpretation;
    float_t invalid_point;
    critical_point_error_reason_t reason;
};

admission_case_t const admission_cases[] = {
    {model::curve_interpretation_t::gain, std::numeric_limits<float_t>::quiet_NaN(),
        critical_point_error_reason_t::nan},
    {model::curve_interpretation_t::gain, std::numeric_limits<float_t>::infinity(),
        critical_point_error_reason_t::positive_infinity},
    {model::curve_interpretation_t::gain, -std::numeric_limits<float_t>::infinity(),
        critical_point_error_reason_t::negative_infinity},
    {model::curve_interpretation_t::sensitivity, std::numeric_limits<float_t>::quiet_NaN(),
        critical_point_error_reason_t::nan},
    {model::curve_interpretation_t::sensitivity, std::numeric_limits<float_t>::infinity(),
        critical_point_error_reason_t::positive_infinity},
    {model::curve_interpretation_t::sensitivity, -std::numeric_limits<float_t>::infinity(),
        critical_point_error_reason_t::negative_infinity},
};

struct gain_compiler_integration_test_t : test::gain_compiler_fixture_t, WithParamInterface<admission_case_t>
{
    using gain_compiler_t = compiler_t<points_builder_t>;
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
        using devices_result_t = gain_compiler_integration_test_t::devices_result_t;
        using apply_result_t = gain_compiler_integration_test_t::apply_result_t;
        using bypass_result_t = gain_compiler_integration_test_t::bypass_result_t;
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
    using gain_bytes_t = std::array<std::byte, sizeof(pipeline_t::gain_t)>;

    gain_compiler_t compile_gain = make_compiler(points_builder_t{});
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

    auto SetUp() -> void override
    {
        device.dpi.value(1000);
        std::get<0>(curves.configs).interpretation.value(GetParam().interpretation);
        profile.curves = curves;
    }

    auto expect_invalid_points() -> void
    {
        auto const points = std::vector<scalar_t>{7, -1, GetParam().invalid_point, 3};
        EXPECT_CALL(mock_shaped_curve_builder, call(_, scalar_t{spline_policy_t::domain_end}))
            .WillOnce(Return(shaped_curve_t{points}));
    }

    auto expected_error() const -> gain_error_t
    {
        return {.detail = critical_point_error_t{.reason = GetParam().reason, .index = 2}};
    }

    auto snapshot_gain() const -> gain_bytes_t
    {
        auto bytes = gain_bytes_t{};
        std::memcpy(bytes.data(), &gain, bytes.size());
        return bytes;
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
    auto const before = snapshot_gain();
    expect_invalid_points();

    ASSERT_FALSE(compile_gain(gain, curves));
    EXPECT_EQ(std::memcmp(&gain, before.data(), before.size()), 0);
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
    EXPECT_CALL(mock_client, devices)
        .WillOnce(Return(std::vector<control::attachment_t>{{.id = attachment, .sysname = "input17"}}));
    ASSERT_TRUE(sut.refresh());
    ASSERT_TRUE(sut.has_selected_attachment());
    expect_invalid_points();

    auto const result = sut.apply(device, profile);
    auto const expected = session_t::apply_error_t{configuration_error_t{expected_error()}};

    EXPECT_EQ(result, (session_t::apply_result_t{std::unexpected{expected}}));
}

TEST_P(gain_compiler_integration_test_t, failed_admission_does_not_prevent_independent_bypass)
{
    EXPECT_CALL(mock_client, devices)
        .WillOnce(Return(std::vector<control::attachment_t>{{.id = attachment, .sysname = "input17"}}));
    ASSERT_TRUE(sut.refresh());
    expect_invalid_points();
    ASSERT_FALSE(sut.apply(device, profile));
    EXPECT_CALL(mock_client, bypass(attachment)).WillOnce(Return(bypass_result_t{}));

    EXPECT_EQ(sut.bypass(), bypass_result_t{});
}

INSTANTIATE_TEST_SUITE_P(points, gain_compiler_integration_test_t, ValuesIn(admission_cases));

} // namespace
} // namespace crv::pipeline::configuration::construction
