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
/// Each part lasts as long as what it describes:
///
/// - The message says why the latest operation failed, or what the user has to do first. An operation that succeeds
///   leaves it empty, because a confirmation would stay long after it stopped being news.
/// - The save failure says that the applied settings are not saved. Only saving makes that untrue, so it outlasts every
///   other operation.
/// - The diagnostic describes the curve that the latest successful application sent to the selected attachment. Every
///   other operation drops it, so it never outlives the application it describes.
class qt_ui_api session_status_t
{
public:
    using quality_report_t = pipeline::configuration::compiler_t::quality_report_t;

    /// failure or request, with no text if there is neither
    auto message() const noexcept -> status_message_t const& { return message_; }

    /// why the applied settings are not saved, if saving them failed
    auto save_failure() const noexcept -> std::optional<status_message_t> const& { return save_failure_; }

    /// quality of the applied curve, if there is anything to say about it
    auto diagnostic() const noexcept -> std::optional<status_message_t> const& { return diagnostic_; }

    /// drops everything but a save failure
    auto clear() -> void;

    auto show_info(QString text) -> void;
    auto show_error(QString text) -> void;

    /// reports that the configuration itself is why an operation failed
    auto show_configuration_error(QString text) -> void;

    /// starts the status of a successful live application, which has not been saved yet
    auto show_applied(quality_report_t const& report) -> void;

    /// drops the failure of an earlier save
    auto show_saved() -> void;

    /// reports that the applied settings were not saved
    auto show_save_failure(QString const& detail) -> void;

    /// drops what described the previous attachment
    ///
    /// A message remains while nothing is selected, because it may be why. An error that blames the configuration
    /// remains in any case, because it applies to every attachment.
    auto change_attachment(bool has_selection) -> void;

    /// drops an error that blames the configuration as it was before an edit
    ///
    /// Everything else remains, because an edit does not affect the device or what was saved.
    auto change_configuration() -> void;

    auto operator==(session_status_t const&) const noexcept -> bool = default;

private:
    auto replace(QString text, status_severity_t severity) -> void;

    auto set_message(QString text, status_severity_t severity) -> void;

    status_message_t message_;
    bool blames_configuration_ = false;
    std::optional<status_message_t> save_failure_;
    std::optional<status_message_t> diagnostic_;
};

} // namespace crv::qt
