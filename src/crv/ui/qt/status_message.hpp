// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <QString>

namespace crv::qt {

/// how strongly a status message calls for attention, from least to most
enum class status_severity_t : uint8_t
{
    info,
    warning,
    error,
};

/// translated text for the session status display
struct status_message_t
{
    QString text;
    status_severity_t severity = status_severity_t::info;

    auto operator==(status_message_t const&) const noexcept -> bool = default;
};

} // namespace crv::qt
