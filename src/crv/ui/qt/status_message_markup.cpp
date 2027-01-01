// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "status_message_markup.hpp"
#include <crv/i18n.hpp>
#include <string>
#include <utility>

namespace crv::qt {
namespace {

// The colors are chosen for the dark background of the graph.
auto heading_markup(status_severity_t severity) -> QString
{
    auto const format = [](char const* color, std::string const& text) {
        return QStringLiteral("<b style=\"color:%1\">%2</b>")
            .arg(QString::fromLatin1(color), QString::fromStdString(text).toHtmlEscaped());
    };

    using enum status_severity_t;
    switch (severity)
    {
        case info: return {};
        case warning: return format("#ffb454", CRV_TR_C("StatusMessage", "Warning"));
        case error: return format("#ffb4a9", CRV_TR_C("StatusMessage", "Error"));
    }
    std::unreachable();
}

} // namespace

auto status_message_markup(status_message_t const& message) -> QString
{
    auto content = heading_markup(message.severity);
    if (!message.text.isEmpty())
    {
        if (!content.isEmpty()) content += "<br>";
        content += message.text.toHtmlEscaped().replace('\n', "<br>");
    }
    if (content.isEmpty()) return {};

    // messages quote paths and system text, whose spaces must survive being copied
    return QStringLiteral("<p style=\"margin-top:0; margin-bottom:8px; white-space:pre-wrap\">") + content + "</p>";
}

} // namespace crv::qt
