// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/composed_curve.hpp>
#include <crv/model/config.hpp>
#include <crv/model/curves/curves.hpp>
#include <crv/ui/command/stack.hpp>
#include <crv/ui/qt/command/stack_adapter.hpp>
#include <crv/ui/qt/i18n.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <crv/ui/qt/property_model.hpp>
#include <crv/ui/qt/session_view.hpp>
#include <QApplication>
#include <QMessageBox>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QTranslator>
#include <QUndoStack>
#include <memory>

namespace crv {

class config_store_t;

// main application
class qt_ui_api app_t : public QApplication
{
    Q_OBJECT

    app_t(int& argc, char** argv);

public:
    static auto construct(int& argc, char** argv) -> std::unique_ptr<app_t>;
    ~app_t() override;

    Q_INVOKABLE void apply();
    Q_INVOKABLE void disable();

    Q_PROPERTY(bool dpiConfigured READ dpiConfigured NOTIFY dpiConfiguredChanged)
    auto dpiConfigured() const noexcept -> bool { return model_root_.device.dpi.value() > 0; }

    Q_PROPERTY(int activeCurveIndex READ activeCurveIndex NOTIFY activeCurveChanged)
    auto activeCurveIndex() const -> int { return static_cast<int>(model_root_.profile.curves.active.value()); }
    Q_INVOKABLE void set_active_curve(int index);

    Q_PROPERTY(QVariant curve READ curve NOTIFY curveChanged)
    auto curve() const -> QVariant { return qt::pack_curve(*curve_); }

    auto notify(QObject* receiver, QEvent* event) -> bool override;

signals:
    void activeCurveChanged();
    void dpiConfiguredChanged();
    void curveChanged(QVariant const& curve);

private:
    auto load_active_curve_model() -> void;
    auto update_curve() -> void;
    auto update_dpi_state() -> void;
    auto on_model_changed(QString path, QVariant const& value) -> void;

    static constexpr char const app_name[] = {"curves"};

    std::unique_ptr<config_store_t> store_;
    std::unique_ptr<qt::session_view_t> session_view_;
    model::root_t model_root_;
    QStringList curve_names_;

    QTranslator translator_;
    i18n::qt::provider_t const provider_;

    using stack_adapter_t = command::qt::stack_adapter_t;
    stack_adapter_t::stack_t command_stack_;
    stack_adapter_t command_stack_adapter_{command_stack_};

    std::unique_ptr<property_model_t> device_model_;
    std::unique_ptr<property_model_t> profile_model_;
    std::unique_ptr<property_model_t> scale_model_;
    std::unique_ptr<property_model_t> offset_model_;
    std::unique_ptr<property_model_t> anchor_model_;
    std::unique_ptr<property_model_t> ceiling_model_;
    std::unique_ptr<property_model_t> specific_curve_model_;

    using composed_curve_t = qt::composed_curve_t;
    std::optional<composed_curve_t> curve_;

    // this must shut down first so it must be declared last
    std::unique_ptr<QQmlApplicationEngine> engine_;
};

} // namespace crv
