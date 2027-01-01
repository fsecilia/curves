// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/status_message.hpp>
#include <QString>

namespace crv::qt {

/// what a status message describes
enum class status_source_t : uint8_t
{
    last_action, // outcome of the latest operation on the live session
    applied_curve, // curve that the latest application sent to the device
    preview, // curve that is being edited
    graph, // samples of the previewed curve over the visible range
};

/// formats a message as rich text for the shared status view
///
/// A warning or error starts with a heading that names its severity and source, so neither depends on color. Ordinary
/// information has no heading. The result is a whole paragraph, so messages from several sources can be concatenated.
/// It is empty if there is nothing to say, which only information without text can express. An error with no text is
/// still an error.
qt_ui_api auto status_message_markup(status_source_t source, status_message_t const& message) -> QString;

} // namespace crv::qt
