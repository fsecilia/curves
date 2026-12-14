// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_model.hpp"
#include <crv/test/test.hpp>
#include <cerrno>
#include <gmock/gmock.h>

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
    auto const apply_result = sut.apply(device, profile, pipeline::configuration::apply_mode_t::active);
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

} // namespace
} // namespace crv::qt
