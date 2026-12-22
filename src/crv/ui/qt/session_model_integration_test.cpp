// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_model.hpp"
#include "session_status.hpp"
#include "session_view.hpp"
#include <crv/test/test.hpp>
#include <QString>
#include <cerrno>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>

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
    static constexpr auto midpoint = float_t{128};

    // Adjacent gains can round to the same logarithm, which makes SmoothGain evaluate to NaN at its midpoint.
    auto author_invalid_curve() -> void
    {
        auto const lower_gain = float_t{512};
        auto const upper_gain = std::nextafter(lower_gain, std::numeric_limits<float_t>::infinity());
        if (std::log(upper_gain) != std::log(lower_gain))
        {
            GTEST_SKIP() << "this math library distinguishes the logarithms, so the curve has no NaN";
        }

        device.dpi.value(800);
        profile.curves.active.value(model::curves::curve_id_t::smooth_gain);
        auto& config = std::get<2>(profile.curves.configs);
        config.interpretation.value(GetParam());
        config.specific.g_t.value(lower_gain);
        config.specific.g_f.value(upper_gain);
        config.specific.v_50.value(midpoint);
        config.specific.elasticity.value(1.0);
    }
};

// StrictMock rejects the apply request that a failed compilation must never send.
TEST_P(session_model_evaluation_integration_test_t, failure_sends_nothing_and_corrected_curve_applies)
{
    auto const valid_profile = profile;
    author_invalid_curve();
    if (IsSkipped()) return;

    auto const failed = sut.apply(device, profile);

    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(compiler_error_message(std::get<compiler_t::error_t>(failed.error())),
        QString{"Curve evaluation failed at input 128: Not a number."});
    Mock::VerifyAndClearExpectations(&mock_io);

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, valid_profile).has_value());
}

INSTANTIATE_TEST_SUITE_P(interpretations, session_model_evaluation_integration_test_t,
    Values(model::curve_interpretation_t::gain, model::curve_interpretation_t::sensitivity));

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

// The last scalar below the domain end leaves a final interval that adaptive quadrature cannot split. StrictMock again
// rejects any apply request sent for the failed compilation.
TEST_F(session_model_integration_test_t, unsplittable_interval_sends_nothing_and_corrected_curve_applies)
{
    device.dpi.value(800);
    auto const valid_profile = profile;
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.interpretation.value(model::curve_interpretation_t::sensitivity);
    synchronous.specific.sync_speed.value(std::nextafter(float_t{256}, float_t{0}));

    auto const failed = sut.apply(device, profile);

    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(compiler_error_message(std::get<compiler_t::error_t>(failed.error())),
        QString{"Could not refine the sensitivity curve: interval [255.99999999999997, 256] is too narrow to check."});
    Mock::VerifyAndClearExpectations(&mock_io);

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, valid_profile).has_value());
}

// Two scalars below the domain end, the final interval can be split, but the rule's samples of it are unresolved.
TEST_F(session_model_integration_test_t, unresolved_interval_sends_nothing_and_corrected_curve_applies)
{
    device.dpi.value(800);
    auto const valid_profile = profile;
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.interpretation.value(model::curve_interpretation_t::sensitivity);
    synchronous.specific.sync_speed.value(std::nextafter(std::nextafter(float_t{256}, float_t{0}), float_t{0}));

    auto const failed = sut.apply(device, profile);

    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(compiler_error_message(std::get<compiler_t::error_t>(failed.error())),
        QString{"Could not integrate the sensitivity curve: interval [255.99999999999994, 256] is too narrow to sample "
                "reliably."});
    Mock::VerifyAndClearExpectations(&mock_io);

    EXPECT_CALL(mock_io, apply(Field(&crv_control_apply_v1_t::attachment_id, selected_attachment.value)))
        .WillOnce(Return(io_result_t{}));
    EXPECT_TRUE(sut.apply(device, valid_profile).has_value());
}

} // namespace
} // namespace crv::qt
