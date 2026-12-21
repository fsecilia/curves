// SPDX-License-Identifier: MIT

/// \file
/// \brief Qt presentation for a live control session
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/pipeline/control/client.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/session_model.hpp>
#include <crv/ui/qt/session_status.hpp>
#include <crv/ui/qt/status_message.hpp>
#include <QObject>
#include <QString>
#include <QStringList>
#include <expected>
#include <memory>
#include <optional>

namespace crv::qt {

// formats configuration compilation failures for the session status display
qt_ui_api auto compiler_error_message(pipeline::configuration::compiler_t::error_t const& error) -> QString;

class qt_ui_api session_view_t : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList attachmentLabels READ attachment_labels NOTIFY attachmentsChanged)
    Q_PROPERTY(int selectedAttachmentIndex READ selected_attachment_index NOTIFY selectedAttachmentChanged)
    Q_PROPERTY(bool hasSelectedAttachment READ has_selected_attachment NOTIFY selectedAttachmentChanged)
    Q_PROPERTY(QString statusText READ status_text NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ status_is_error NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsWarning READ status_is_warning NOTIFY statusChanged)

public:
    using open_result_t = std::expected<std::unique_ptr<session_view_t>, pipeline::control::error_t>;

    [[nodiscard]] static auto open() -> open_result_t;
    static auto control_error_message(pipeline::control::error_t const& error) -> QString;

    auto attachment_labels() const -> QStringList;
    auto selected_attachment_index() const noexcept -> int;
    auto has_selected_attachment() const noexcept -> bool;
    auto status_text() const -> QString { return status_.text(); }
    auto status_is_error() const noexcept -> bool { return status_.severity() == status_severity_t::error; }
    auto status_is_warning() const noexcept -> bool { return status_.severity() == status_severity_t::warning; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void selectAttachment(int index);

    auto apply(model::device_t const& device, model::profile_t const& profile) -> bool;
    auto disable() -> bool;
    auto report_saved() -> void;
    auto report_save_failure(QString const& detail) -> void;

signals:
    void attachmentsChanged();
    void selectedAttachmentChanged();
    void statusChanged();

private:
    explicit session_view_t(session_model_t model) noexcept;

    auto refresh_model() -> std::optional<pipeline::control::error_t>;
    auto present_apply_error(session_model_t::apply_result_t::error_type const& error) -> void;
    auto present_control_error(pipeline::control::error_t const& error) -> void;
    auto set_status(session_status_t next) -> void;
    auto show_info(QString text) -> void;
    auto show_error(QString text) -> void;

    session_model_t model_;
    session_status_t status_;
};

} // namespace crv::qt
