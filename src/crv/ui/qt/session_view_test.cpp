// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_view.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>
#include <cerrno>
#include <format>
#include <system_error>

namespace crv::qt {
namespace {

using namespace testing;

struct bypass_message_case_t
{
    pipeline::control::error_t error;
    char const* message;
};

bypass_message_case_t const bypass_message_cases[] = {
    {{.code = pipeline::control::error_code_t::bypass_unsupported, .native_error = ENOTTY},
        "The Curves driver does not support independent bypass. Update the driver."},
    {{.code = pipeline::control::error_code_t::bypass_failed, .native_error = EIO},
        "Could not disable acceleration for the selected device."},
};

struct session_view_bypass_message_test_t : TestWithParam<bypass_message_case_t>
{
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_bypass_message_test_t, reports_specific_failure_and_native_error)
{
    auto const& test_case = GetParam();
    auto const native_error = test_case.error.native_error;
    auto const native_message = std::error_code{static_cast<int>(native_error), std::generic_category()}.message();
    auto const expected
        = QString::fromStdString(std::format("{}\nerrno {}: {}", test_case.message, native_error, native_message));

    EXPECT_EQ(session_view_t::control_error_message(test_case.error), expected);
}

INSTANTIATE_TEST_SUITE_P(errors, session_view_bypass_message_test_t, ValuesIn(bypass_message_cases));

} // namespace
} // namespace crv::qt
