// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "status_message_markup.hpp"
#include <crv/i18n.hpp>
#include <string>
#include <utility>

namespace crv::qt {
namespace {

auto source_name(status_source_t source) -> std::string
{
    using enum status_source_t;
    switch (source)
    {
        case last_action: return CRV_TR_C("StatusMessage", "last action");
        case applied_curve: return CRV_TR_C("StatusMessage", "last applied curve");
        case preview: return CRV_TR_C("StatusMessage", "current preview");
        case graph: return CRV_TR_C("StatusMessage", "graph");
    }
    std::unreachable();
}

// The colors are chosen for the dark background of the graph.
auto heading_markup(status_source_t source, status_severity_t severity) -> QString
{
    auto const format = [](char const* color, std::string const& text) {
        return QStringLiteral("<b style=\"color:%1\">%2</b>")
            .arg(QString::fromLatin1(color), QString::fromStdString(text).toHtmlEscaped());
    };

    using enum status_severity_t;
    switch (severity)
    {
        case info: return {};
        case warning: return format("#ffb454", CRV_TR_C("StatusMessage", "Warning ({})", source_name(source)));
        case error: return format("#ffb4a9", CRV_TR_C("StatusMessage", "Error ({})", source_name(source)));
    }
    std::unreachable();
}

} // namespace

auto status_message_markup(status_source_t source, status_message_t const& message) -> QString
{
    auto content = heading_markup(source, message.severity);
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
