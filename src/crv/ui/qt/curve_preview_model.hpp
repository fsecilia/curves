// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/qt/curve_preview.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <QObject>
#include <QVariant>

namespace crv::qt {

/// publishes the current curve preview to qml
///
/// The target and its diagnostic share one property and one signal, so qml never observes one without the other.
class qt_ui_api curve_preview_model_t : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariant preview READ preview NOTIFY previewChanged)

public:
    using QObject::QObject;

    auto preview() const -> QVariant { return pack_curve_preview(preview_); }

    /// replaces the whole preview, discarding the previous target or diagnostic
    auto publish(curve_preview_t preview) -> void;

signals:
    void previewChanged();

private:
    curve_preview_t preview_;
};

} // namespace crv::qt
