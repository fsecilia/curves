// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph.hpp"
#include <crv/i18n.hpp>
#include <crv/ui/qt/graph_sample_message.hpp>
#include <crv/ui/qt/quality_report_message.hpp>
#include <QQuickWindow>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace crv {

namespace {

// Both traces are ratios of output speed to input speed, so they share the axes. Only their colors tell them apart.
auto const gain_color = QColor{Qt::cyan};
auto const differential_sensitivity_color = QColor{Qt::magenta};

// describes why there is no target to sample
//
// The prefix keeps the failure visible even if its detail is empty.
auto preview_failure_message(qt::curve_preview_failure_t const& failure) -> QString
{
    return QString::fromStdString(
        CRV_TR_C("GraphWidget", "Curve preview unavailable: {}", failure.message.toStdString()));
}

} // namespace

GraphWidget::GraphWidget(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setSmooth(true);
}

void GraphWidget::setDomain(QRectF const& domain)
{
    auto clamped_domain = domain;
    if (clamped_domain.width() < min_domain_width) clamped_domain.setWidth(min_domain_width);
    if (clamped_domain.height() < min_domain_height) clamped_domain.setHeight(min_domain_height);

    // Prevent excessive negative panning (assuming 0 is physical floor)
    // if (clamped_domain.left() < -10.0) clamped_domain.moveLeft(-10.0);
    // if (clamped_domain.bottom() < -2.0) clamped_domain.moveBottom(-2.0);

    if (domain_ != clamped_domain)
    {
        domain_ = clamped_domain;
        emit domainChanged();
        on_curve_changed();
    }
}

void GraphWidget::setDpi(int dpi)
{
    if (dpi_ != dpi)
    {
        dpi_ = std::max(0, dpi);
        emit dpiChanged();
        on_curve_changed();
    }
}

void GraphWidget::setPreview(QVariant const& preview)
{
    preview_ = qt::unpack_curve_preview(preview);
    emit previewChanged();
    on_curve_changed();
}

auto GraphWidget::pan(QPointF const& delta) -> void
{
    if (width() <= 0.0 || height() <= 0.0) return;

    auto const domain_dx = -(delta.x() / width()) * domain_.width();
    auto const domain_dy = (delta.y() / height()) * domain_.height();

    setDomain(QRectF(domain_.x() + domain_dx, domain_.y() + domain_dy, domain_.width(), domain_.height()));
}

auto GraphWidget::zoom(QPointF const& angle_delta, QPointF const& mouse_pos) -> void
{
    if (width() <= 0.0 || height() <= 0.0) return;

    auto const ratio_x = mouse_pos.x() / width();
    auto const ratio_y = 1.0 - (mouse_pos.y() / height());

    auto const cursor_domain_x = domain_.x() + ratio_x * domain_.width();
    auto const cursor_domain_y = domain_.y() + ratio_y * domain_.height();

    auto const zoom_factor = angle_delta.y() > 0 ? 0.9 : 1.1;

    auto const new_width = std::max(domain_.width() * zoom_factor, min_domain_width);
    auto const new_height = std::max(domain_.height() * zoom_factor, min_domain_height);

    setDomain(
        QRectF(cursor_domain_x - ratio_x * new_width, cursor_domain_y - ratio_y * new_height, new_width, new_height));
}

auto GraphWidget::geometryChange(QRectF const& new_geom, QRectF const& old_geom) -> void
{
    QQuickPaintedItem::geometryChange(new_geom, old_geom);
    if (new_geom.size() != old_geom.size()) on_curve_changed();
}

auto GraphWidget::itemChange(ItemChange change, ItemChangeData const& data) -> void
{
    QQuickPaintedItem::itemChange(change, data);

    switch (change)
    {
        case ItemDevicePixelRatioHasChanged: on_curve_changed(); break;

        case ItemSceneChange:
            if (data.window) on_curve_changed();
            else
            {
                sampler_.clear();
                update();
            }
            break;

        default: break;
    }
}

auto GraphWidget::paint(QPainter* painter) -> void
{
    painter->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    auto const rect = boundingRect();
    painter->fillRect(rect, QColor("#1e1e1e"));

    if (dpi_ == 0)
    {
        painter->setPen(QColor(255, 255, 255, 150));
        painter->drawText(
            rect, Qt::AlignCenter, QString::fromStdString(CRV_TR_C("GraphWidget", "Enter mouse DPI to continue.")));
        return;
    }

    if (auto const* failure = preview_.failure())
    {
        draw_error(painter, preview_failure_message(*failure));
        return;
    }

    auto const& result = sampler_.result();
    if (result && !*result)
    {
        // the sampler has a result only while there is a target
        auto const curve_input
            = preview_.target()->integration() ? qt::curve_input_t::sampled_or_integrated : qt::curve_input_t::sampled;
        draw_error(painter, qt::graph_sample_failure_message(result->error(), curve_input));
        return;
    }

    grid_renderer_.draw(painter, rect, domain_);
    if (!result) return;

    painter->save();

    auto const scale_x = rect.width() / domain_.width();
    auto const scale_y = rect.height() / domain_.height();

    painter->translate(0, rect.height());
    painter->scale(scale_x, -scale_y);
    painter->translate(-domain_.x(), -domain_.y());

    drawCurves(painter, *result->value());

    painter->restore();

    draw_annotations(painter);
}

auto GraphWidget::sample_count() const -> int_t
{
    auto const* win = window();
    assert(win);
    auto const count = std::round(width() * win->effectiveDevicePixelRatio());
    auto const limit = std::ldexp(scalar_t{1}, std::numeric_limits<int_t>::digits);
    // A negative count is rejected by the sampler, not treated as a missing sampling context.
    if (!std::isfinite(count) || count < 0 || count >= limit) return -1;
    return static_cast<int_t>(count);
}

auto GraphWidget::draw_error(QPainter* painter, QString const& message) -> void
{
    painter->setPen(QColor("#ffb4a9"));
    auto const flags = static_cast<int>(Qt::AlignCenter) | static_cast<int>(Qt::TextWordWrap);
    painter->drawText(boundingRect().adjusted(8, 8, -8, -8), flags, message);
}

// names the traces, and warns if the target behind them is less accurate than a published gain should be
auto GraphWidget::draw_annotations(QPainter* painter) -> void
{
    legend_entry_t const entries[] = {
        {QString::fromStdString(CRV_TR_C("GraphWidget", "Applied gain")), gain_color},
        {QString::fromStdString(CRV_TR_C("GraphWidget", "Differential sensitivity")), differential_sensitivity_color},
    };
    auto const legend = legend_renderer_.draw(painter, boundingRect(), entries);

    auto const excessive_error = preview_.target()->excessive_integration_error();
    if (!excessive_error) return;

    static constexpr auto tick_label_width = 58.0;
    static constexpr auto padding = 6.0;
    auto const available = boundingRect().adjusted(tick_label_width, legend.bottom() + padding, -14, -14);
    auto const flags
        = static_cast<int>(Qt::AlignTop) | static_cast<int>(Qt::AlignRight) | static_cast<int>(Qt::TextWordWrap);
    auto const message = qt::integration_error_message(*excessive_error, qt::retained_target_t::gain_tolerance);

    // keep the warning readable where a trace passes behind it
    auto const area = painter->boundingRect(available, flags, message);
    painter->fillRect(area.adjusted(-padding, -padding, padding, padding), legend_renderer_t::background());
    painter->setPen(QColor("#ffb454"));
    painter->drawText(available, flags, message);
}

auto GraphWidget::drawCurves(QPainter* painter, sampler_t::plot_t const& plot) -> void
{
    auto differential_sensitivity_pen = QPen{differential_sensitivity_color, 0.0};
    differential_sensitivity_pen.setWidthF(1.6);
    differential_sensitivity_pen.setCosmetic(true);
    painter->setPen(differential_sensitivity_pen);
    painter->drawPolyline(plot.differential_sensitivity_points);

    auto gain_pen = QPen{gain_color, 0.0};
    gain_pen.setWidthF(2.1);
    gain_pen.setCosmetic(true);
    painter->setPen(gain_pen);
    painter->drawPolyline(plot.gain_points);
}

auto GraphWidget::updateCurves() -> void
{
    auto const* target = preview_.target();
    if (!window() || !target || dpi_ == 0)
    {
        sampler_.clear();
        return;
    }

    auto const count = sample_count();
    if (count == 0)
    {
        sampler_.clear();
        return;
    }

    sampler_.update(*target, {.left = domain_.left(), .width = domain_.width(), .sample_count = count});
}

auto GraphWidget::on_curve_changed() -> void
{
    updateCurves();
    update();
}

} // namespace crv
