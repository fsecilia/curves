// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/graph_sampler.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <crv/ui/qt/widgets/graph/grid_renderer.hpp>
#include <QPainter>
#include <QPolygonF>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>
#include <QtQmlIntegration>
#include <optional>

namespace crv {

class qt_ui_api GraphWidget : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QRectF domain READ domain WRITE setDomain NOTIFY domainChanged)
    Q_PROPERTY(int dpi READ dpi WRITE setDpi NOTIFY dpiChanged)

    Q_PROPERTY(QVariant curve READ curve WRITE setCurve NOTIFY curveChanged)

public:
    using composed_curve_t = qt::composed_curve_t;

    explicit GraphWidget(QQuickItem* parent = nullptr);

    auto geometryChange(QRectF const& new_geom, QRectF const& old_geom) -> void override;
    auto itemChange(ItemChange change, ItemChangeData const& data) -> void override;
    auto paint(QPainter* painter) -> void override;

    QRectF domain() const { return domain_; }
    void setDomain(QRectF const& domain);

    int dpi() const { return dpi_; }
    void setDpi(int dpi);

    auto curve() const -> QVariant { return curve_ ? qt::pack_curve(*curve_) : QVariant{}; }
    void setCurve(QVariant const& curve);

    Q_INVOKABLE void pan(QPointF const& delta);
    Q_INVOKABLE void zoom(QPointF const& angle_delta, QPointF const& mouse_pos);

signals:
    void domainChanged();
    void dpiChanged();
    void curveChanged();

private:
    using scalar_t = float_t;
    using sampler_t = ui::graph_sampler_t<scalar_t, QPolygonF>;

    auto sample_count() const -> int_t;
    auto drawCurves(QPainter* painter, sampler_t::plot_t const& plot) -> void;
    auto updateCurves() -> void;
    auto on_curve_changed() -> void;

    std::optional<composed_curve_t> curve_;
    grid_renderer_t grid_renderer_;
    QRectF domain_{0.0, 0.0, 15.0, 15.0};
    int dpi_ = 0;

    static constexpr auto min_domain_width = scalar_t{1e-2};
    static constexpr auto min_domain_height = scalar_t{1e-2};

    sampler_t sampler_;
};

} // namespace crv
