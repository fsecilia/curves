// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/status_message.hpp>
#include <QString>
#include <optional>

namespace crv::qt {

/// status of the live session, including the quality of the last applied curve
///
/// The message is the outcome of the latest operation. The diagnostic describes the curve that the latest successful
/// application sent to the selected attachment. It is kept apart from the message so that the result of saving can
/// replace one without losing the other. Every other operation replaces both, so a diagnostic never outlives the
/// application it describes.
class qt_ui_api session_status_t
{
public:
    using quality_report_t = pipeline::configuration::compiler_t::quality_report_t;

    /// outcome of the latest operation, with no text if there is nothing to report
    auto message() const noexcept -> status_message_t const& { return message_; }

    /// quality of the applied curve, if there is anything to say about it
    auto diagnostic() const noexcept -> std::optional<status_message_t> const& { return diagnostic_; }

    auto clear() -> void;
    auto show_info(QString text) -> void;
    auto show_error(QString text) -> void;

    /// starts the status of a successful live application, which has not been saved yet
    auto show_applied(quality_report_t const& report) -> void;

    /// reports that the applied configuration was saved, and keeps its diagnostic
    auto show_saved() -> void;

    /// reports that the applied configuration was not saved, and keeps its diagnostic
    auto show_save_failure(QString const& detail) -> void;

    /// drops what described the previous attachment
    ///
    /// Errors remain until another operation replaces them. Other messages remain only while nothing is selected.
    auto change_attachment(bool has_selection) -> void;

    auto operator==(session_status_t const&) const noexcept -> bool = default;

private:
    auto replace(QString text, status_severity_t severity) -> void;

    status_message_t message_;
    std::optional<status_message_t> diagnostic_;
};

} // namespace crv::qt
