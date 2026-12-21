// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_status.hpp"
#include <crv/i18n.hpp>
#include <crv/ui/qt/quality_report_message.hpp>
#include <algorithm>
#include <utility>

namespace crv::qt {

auto session_status_t::text() const -> QString
{
    if (!diagnostic_) return message_.text;
    if (message_.text.isEmpty()) return diagnostic_->text;
    return message_.text + "\n\n" + diagnostic_->text;
}

auto session_status_t::severity() const noexcept -> status_severity_t
{
    return diagnostic_ ? std::max(message_.severity, diagnostic_->severity) : message_.severity;
}

auto session_status_t::clear() -> void
{
    replace({}, status_severity_t::info);
}

auto session_status_t::show_info(QString text) -> void
{
    replace(std::move(text), status_severity_t::info);
}

auto session_status_t::show_error(QString text) -> void
{
    replace(std::move(text), status_severity_t::error);
}

auto session_status_t::show_applied(quality_report_t const& report) -> void
{
    message_ = {};
    diagnostic_ = quality_report_message(report);
}

auto session_status_t::show_saved() -> void
{
    message_ = {.text = QString::fromStdString(CRV_TR("Configuration applied and saved.")),
        .severity = status_severity_t::info};
}

auto session_status_t::show_save_failure(QString const& detail) -> void
{
    auto text
        = QString::fromStdString(CRV_TR("Live configuration was applied, but saving the authored settings failed."));
    if (!detail.isEmpty()) text += "\n" + detail;
    message_ = {.text = std::move(text), .severity = status_severity_t::error};
}

auto session_status_t::change_attachment(bool has_selection) -> void
{
    diagnostic_.reset();
    if (has_selection && message_.severity != status_severity_t::error) message_ = {};
}

auto session_status_t::replace(QString text, status_severity_t severity) -> void
{
    message_ = {.text = std::move(text), .severity = severity};
    diagnostic_.reset();
}

} // namespace crv::qt
