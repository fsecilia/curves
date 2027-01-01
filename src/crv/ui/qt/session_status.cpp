// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_status.hpp"
#include <crv/i18n.hpp>
#include <crv/ui/qt/quality_report_message.hpp>
#include <utility>

namespace crv::qt {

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

auto session_status_t::show_configuration_error(QString text) -> void
{
    show_error(std::move(text));
    blames_configuration_ = true;
}

auto session_status_t::show_applied(quality_report_t const& report) -> void
{
    set_message({}, status_severity_t::info);
    diagnostic_ = quality_report_message(report);
}

auto session_status_t::show_saved() -> void
{
    save_failure_.reset();
}

auto session_status_t::show_save_failure(QString const& detail) -> void
{
    auto text = QString::fromStdString(CRV_TR("The applied settings could not be saved."));
    if (!detail.isEmpty()) text += "\n" + detail;
    save_failure_ = {.text = std::move(text), .severity = status_severity_t::error};
}

auto session_status_t::change_attachment(bool has_selection) -> void
{
    diagnostic_.reset();
    if (has_selection && !blames_configuration_) set_message({}, status_severity_t::info);
}

auto session_status_t::change_configuration() -> void
{
    if (blames_configuration_) set_message({}, status_severity_t::info);
}

auto session_status_t::replace(QString text, status_severity_t severity) -> void
{
    set_message(std::move(text), severity);
    diagnostic_.reset();
}

auto session_status_t::set_message(QString text, status_severity_t severity) -> void
{
    message_ = {.text = std::move(text), .severity = severity};
    blames_configuration_ = false;
}

} // namespace crv::qt
