// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_model.hpp"
#include "session_status.hpp"
#include "session_view.hpp"
#include <crv/serialization/toml/toml.hpp>
#include <crv/test/test.hpp>
#include <QString>
#include <cerrno>
#include <gmock/gmock.h>
#include <limits>
#include <sstream>

namespace crv::qt {
namespace {

using namespace testing;

struct session_model_integration_test_t : Test
{
    using io_result_t = std::expected<void, int_t>;
    using attachment_id_t = pipeline::control::attachment_id_t;
    using compiler_t = pipeline::configuration::compiler_t;

    struct mock_io_t
    {
        virtual ~mock_io_t() = default;
        MOCK_METHOD(io_result_t, get_device, (crv_control_device_v1_t&), (const));
        MOCK_METHOD(io_result_t, apply, (crv_control_apply_v1_t const&), (const));
        MOCK_METHOD(io_result_t, bypass, (crv_control_bypass_v1_t const&), (const));
    };
    StrictMock<mock_io_t> mock_io;

    struct io_t
    {
        mock_io_t* mock;
        auto get_device(crv_control_device_v1_t& request) const -> io_result_t { return mock->get_device(request); }
        auto apply(crv_control_apply_v1_t const& request) const -> io_result_t { return mock->apply(request); }
        auto bypass(crv_control_bypass_v1_t const& request) const -> io_result_t { return mock->bypass(request); }
    };

    using client_t = pipeline::control::generic::client_t<io_t>;
    using session_t = pipeline::control::generic::session_t<compiler_t, client_t>;
    using sut_t = generic::session_model_t<session_t>;

    sut_t sut{session_t{compiler_t{}, client_t{io_t{&mock_io}}}};
    model::device_t device;
    model::profile_t profile;
    static constexpr auto selected_attachment = attachment_id_t{0x20000000000001};

    auto SetUp() -> void override
    {
        auto sequence = InSequence{};
        EXPECT_CALL(mock_io, get_device(Field(&crv_control_device_v1_t::after_attachment_id, 0u)))
            .WillOnce([](crv_control_device_v1_t& request) {
                request.attachment_id = 7;
                return io_result_t{};
            });
        EXPECT_CALL(mock_io, get_device(Field(&crv_control_device_v1_t::after_attachment_id, 7u)))
            .WillOnce([](crv_control_device_v1_t& request) {
                request.attachment_id = selected_attachment.value;
                return io_result_t{};
            });
        EXPECT_CALL(
            mock_io, get_device(Field(&crv_control_device_v1_t::after_attachment_id, selected_attachment.value)))
            .WillOnce(Return(std::unexpected{int_t{ENOENT}}));
        ASSERT_TRUE(sut.refresh().has_value());
        sut.set_selected_attachment_index(1);
    }
};

TEST_F(session_model_integration_test_t, invalid_authored_configuration_does_not_prevent_bypass)
{
    device.dpi.value(0);
    auto const apply_result = sut.apply(device, profile);
    ASSERT_FALSE(apply_result.has_value());
    ASSERT_TRUE(std::holds_alternative<compiler_t::error_t>(apply_result.error()));
    EXPECT_CALL(mock_io, bypass(Field(&crv_control_bypass_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));

    EXPECT_EQ(sut.bypass(), sut_t::bypass_result_t{});
}

TEST_F(session_model_integration_test_t, old_driver_bypass_failure_reaches_model_without_fallback)
{
    EXPECT_CALL(mock_io, bypass(Field(&crv_control_bypass_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(std::unexpected{int_t{ENOTTY}}));

    EXPECT_EQ(sut.bypass(),
        (sut_t::bypass_result_t{std::unexpected{pipeline::control::error_t{
            .code = pipeline::control::error_code_t::bypass_unsupported, .native_error = ENOTTY}}}));
}

struct session_model_evaluation_integration_test_t : session_model_integration_test_t,
                                                     WithParamInterface<model::curve_interpretation_t>
{
    // The rise is valid but so small that slope/rise overflows, which makes the ramp evaluate to NaN at the origin.
    auto author_defective_curve() -> void
    {
        device.dpi.value(800);
        profile.curves.active.value(model::curves::curve_id_t::saturating_ramp);
        auto& config = std::get<3>(profile.curves.configs);
        config.interpretation.value(GetParam());
        config.specific.baseline.value(0.0);
        config.specific.limit.value(1e-320);
    }
};

// StrictMock rejects the apply request that a failed compilation must never send.
TEST_P(session_model_evaluation_integration_test_t, failure_sends_nothing_and_corrected_curve_applies)
{
    auto const valid_profile = profile;
    author_defective_curve();

    auto const failed = sut.apply(device, profile);

    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(compiler_error_message(std::get<compiler_t::error_t>(failed.error())),
        QString{"Curve evaluation failed at input 0: Not a number."});
    Mock::VerifyAndClearExpectations(&mock_io);

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, valid_profile).has_value());
}

INSTANTIATE_TEST_SUITE_P(interpretations, session_model_evaluation_integration_test_t,
    Values(model::curve_interpretation_t::gain, model::curve_interpretation_t::sensitivity));

struct invalid_curve_case_t
{
    char const* name;
    void (*author)(model::curves_t& curves); // selects and configures a curve
    char const* message;
};

struct session_model_invalid_curve_integration_test_t : session_model_integration_test_t,
                                                        WithParamInterface<invalid_curve_case_t>
{
    session_model_invalid_curve_integration_test_t() { device.dpi.value(800); }

    // saves the authored profile to a document and loads it into the default one
    auto load_invalid_curve() -> void
    {
        auto authored = profile;
        GetParam().author(authored.curves);
        auto document = std::stringstream{};
        serialization::tomlpp::serializer_t{}(authored, document);
        serialization::tomlpp::deserializer_t{}(document, profile);
    }
};

TEST_P(session_model_invalid_curve_integration_test_t, failure_sends_nothing_and_corrected_curve_applies)
{
    auto const valid_profile = profile;
    load_invalid_curve();

    auto const failed = sut.apply(device, profile);

    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(
        compiler_error_message(std::get<compiler_t::error_t>(failed.error())), QString::fromUtf8(GetParam().message));
    Mock::VerifyAndClearExpectations(&mock_io);

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, valid_profile).has_value());
}

invalid_curve_case_t const invalid_curve_cases[] = {
    {"synchronous_nan_gamma",
        [](model::curves_t& curves) {
            std::get<0>(curves.configs).specific.gamma.value(std::numeric_limits<float_t>::quiet_NaN());
        },
        "Curve parameter gamma is outside the supported range."},
    {"log_normal_zero_peak",
        [](model::curves_t& curves) {
            curves.active.value(model::curves::curve_id_t::log_normal);
            std::get<1>(curves.configs).specific.accel_peak.value(0.0);
        },
        "Curve parameter accel_peak is outside the supported range."},
    {"saturating_ramp_limit_below_baseline",
        [](model::curves_t& curves) {
            curves.active.value(model::curves::curve_id_t::saturating_ramp);
            std::get<3>(curves.configs).specific.limit.value(0.5);
        },
        "Saturating ramp limit must be finite and above the baseline."},
    {"smooth_gain_reversed_gains",
        [](model::curves_t& curves) {
            curves.active.value(model::curves::curve_id_t::smooth_gain);
            std::get<2>(curves.configs).specific.g_f.value(0.5);
        },
        "Smooth gain g_f must be finite and above g_t."},
};
INSTANTIATE_TEST_SUITE_P(profiles, session_model_invalid_curve_integration_test_t, ValuesIn(invalid_curve_cases),
    test_name_generator_t<invalid_curve_case_t>{});

struct session_model_quality_integration_test_t : session_model_integration_test_t,
                                                  WithParamInterface<model::curve_interpretation_t>
{
    session_model_quality_integration_test_t()
    {
        device.dpi.value(800);
        std::get<0>(profile.curves.configs).interpretation.value(GetParam());
        std::get<2>(profile.curves.configs).interpretation.value(GetParam());
    }

    // applies the profile and takes its status through a successful save
    auto apply_and_save() -> session_status_t
    {
        EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
            .WillOnce(Return(io_result_t{}));
        auto status = session_status_t{};
        status.show_applied(sut.apply(device, profile).value());
        status.show_saved();
        return status;
    }
};

TEST_P(session_model_quality_integration_test_t, converged_curve_reports_ordinary_success)
{
    auto const status = apply_and_save();
    EXPECT_EQ(status.text(), "Configuration applied and saved.");
    EXPECT_EQ(status.severity(), status_severity_t::info);
}

// The transition of this curve is much narrower than the minimum width, so only the segment around it is limited.
TEST_P(session_model_quality_integration_test_t, limited_curve_is_applied_with_a_warning)
{
    profile.curves.active.value(model::curves::curve_id_t::smooth_gain);
    auto& smooth_gain = std::get<2>(profile.curves.configs).specific;
    smooth_gain.v_50.value(0.001);
    smooth_gain.elasticity.value(1000.0);

    auto const status = apply_and_save();

    EXPECT_EQ(status.severity(), status_severity_t::warning);
    EXPECT_THAT(status.text().toStdString(),
        AllOf(StartsWith("Configuration applied and saved.\n\nWarning: "), HasSubstr("minimum segment width reached: "),
            HasSubstr("Affected velocities: within 0.00099"), HasSubstr(" to 0.00100")));
}

INSTANTIATE_TEST_SUITE_P(interpretations, session_model_quality_integration_test_t,
    Values(model::curve_interpretation_t::gain, model::curve_interpretation_t::sensitivity));

// Just below the domain end, the sync speed leaves a final interval that quadrature cannot resolve. The integration
// partition omits that point, so the curve still applies.
struct session_model_unresolved_knot_integration_test_t : session_model_integration_test_t, WithParamInterface<float_t>
{};

TEST_P(session_model_unresolved_knot_integration_test_t, sensitivity_applies)
{
    device.dpi.value(800);
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.interpretation.value(model::curve_interpretation_t::sensitivity);
    synchronous.specific.sync_speed.value(GetParam());

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, profile).has_value());
}

// one and two representable steps below 256
INSTANTIATE_TEST_SUITE_P(
    sync_speeds, session_model_unresolved_knot_integration_test_t, Values(0x1.fffffffffffffp7, 0x1.ffffffffffffep7));

} // namespace
} // namespace crv::qt
