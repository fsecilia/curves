// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/graph_sampler.hpp>
#include <crv/ui/qt/curve_preview.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <crv/ui/qt/widgets/graph/grid_renderer.hpp>
#include <crv/ui/qt/widgets/graph/legend_renderer.hpp>
#include <QPainter>
#include <QPolygonF>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <QtQmlIntegration>

namespace crv {

class qt_ui_api GraphWidget : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QRectF domain READ domain WRITE setDomain NOTIFY domainChanged)
    Q_PROPERTY(int dpi READ dpi WRITE setDpi NOTIFY dpiChanged)

    // whole preview state, as packed by pack_curve_preview()
    Q_PROPERTY(QVariant preview READ preview WRITE setPreview NOTIFY previewChanged)

    // diagnostics of the preview and of its samples, formatted by status_message_markup()
    Q_PROPERTY(QString statusMarkup READ status_markup NOTIFY statusMarkupChanged)

    // part of the graph where status messages cover neither the legend nor the tick labels
    Q_PROPERTY(QRectF statusArea READ status_area NOTIFY statusAreaChanged)

public:
    explicit GraphWidget(QQuickItem* parent = nullptr);

    auto geometryChange(QRectF const& new_geom, QRectF const& old_geom) -> void override;
    auto itemChange(ItemChange change, ItemChangeData const& data) -> void override;
    auto paint(QPainter* painter) -> void override;

    QRectF domain() const { return domain_; }
    void setDomain(QRectF const& domain);

    int dpi() const { return dpi_; }
    void setDpi(int dpi);

    auto preview() const -> QVariant { return qt::pack_curve_preview(preview_); }
    void setPreview(QVariant const& preview);

    auto status_markup() const -> QString { return status_markup_; }
    auto status_area() const -> QRectF;

    Q_INVOKABLE void pan(QPointF const& delta);
    Q_INVOKABLE void zoom(QPointF const& angle_delta, QPointF const& mouse_pos);

signals:
    void domainChanged();
    void dpiChanged();
    void previewChanged();
    void statusMarkupChanged();
    void statusAreaChanged();

private:
    using scalar_t = qt::retained_target_t::scalar_t;
    using sampler_t = ui::graph_sampler_t<scalar_t, QPolygonF>;

    auto sample_count() const -> int_t;
    auto create_status_markup() const -> QString;
    auto update_status() -> void;
    auto drawCurves(QPainter* painter, sampler_t::plot_t const& plot) -> void;
    auto updateCurves() -> void;
    auto on_curve_changed() -> void;

    qt::curve_preview_t preview_;
    grid_renderer_t grid_renderer_;
    legend_renderer_t legend_renderer_;
    QRectF domain_{0.0, 0.0, 15.0, 15.0};
    int dpi_ = 0;
    QString status_markup_;

    static constexpr auto min_domain_width = scalar_t{1e-2};
    static constexpr auto min_domain_height = scalar_t{1e-2};

    sampler_t sampler_;
};

} // namespace crv
