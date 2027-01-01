// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/status_message.hpp>
#include <QString>

namespace crv::qt {

/// formats a message as rich text for the shared status view
///
/// A warning or error starts with a heading that names its severity, so that does not depend on color. Ordinary
/// information has no heading. The result is a whole paragraph, so messages from several sources can be concatenated.
/// It is empty if there is nothing to say, which only information without text can express. An error with no text is
/// still an error.
qt_ui_api auto status_message_markup(status_message_t const& message) -> QString;

} // namespace crv::qt
