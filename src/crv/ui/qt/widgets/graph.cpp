// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph.hpp"
#include <crv/i18n.hpp>
#include <QQuickWindow>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <string>

namespace crv {

namespace {

// translates the evaluator's own diagnostic without inferring its numerical cause
auto evaluation_error_message(shaping::curve_evaluation_error_t reason) -> std::string
{
    using enum shaping::curve_evaluation_error_t;
    switch (reason)
    {
        case negative_finite_result: return CRV_TR_C("GraphWidget", "Negative result.");
        case negative_infinity: return CRV_TR_C("GraphWidget", "Negative infinity.");
        case nan: return CRV_TR_C("GraphWidget", "Not a number.");
        case unexpected_positive_infinity: return CRV_TR_C("GraphWidget", "Unexpected positive infinity.");
        case positive_infinite_primal: return CRV_TR_C("GraphWidget", "Positive infinite primal value.");
        case nonfinite_derivative: return CRV_TR_C("GraphWidget", "Nonfinite derivative.");
        case nonfinite_input_tangent: return CRV_TR_C("GraphWidget", "Nonfinite input tangent.");
    }
    throw std::logic_error{"unknown curve evaluation error"};
}

// describes a rejected sample without attributing it to an evaluator exception
auto sample_error_message(ui::graph_sample_error_t reason) -> std::string
{
    using enum ui::graph_sample_error_t;
    switch (reason)
    {
        case invalid_range: return CRV_TR_C("GraphWidget", "Graph sampling range is not representable.");
        case nonfinite_primal: return CRV_TR_C("GraphWidget", "Curve returned a nonfinite value.");
        case nonfinite_tangent: return CRV_TR_C("GraphWidget", "Curve returned a nonfinite derivative.");
    }
    throw std::logic_error{"unknown graph sample error"};
}

// describes why a graph update could not publish any samples
template <typename scalar_t> auto graph_error_message(ui::graph_sample_failure_t<scalar_t> const& failure) -> QString
{
    auto message = std::string{};
    if (auto const* reason = std::get_if<shaping::curve_evaluation_error_t>(&failure.reason))
    {
        message = CRV_TR_C("GraphWidget", "Curve evaluation failed: {}", evaluation_error_message(*reason));
    }
    else message = sample_error_message(std::get<ui::graph_sample_error_t>(failure.reason));

    if (failure.coordinate) { message = CRV_TR_C("GraphWidget", "{}\nSample input: {}", message, *failure.coordinate); }
    return QString::fromStdString(message);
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

void GraphWidget::setCurve(QVariant const& curve)
{
    curve_ = qt::unpack_curve(curve);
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

    auto const& result = sampler_.result();
    if (result && !*result)
    {
        painter->setPen(QColor("#ffb4a9"));
        auto const flags = static_cast<int>(Qt::AlignCenter) | static_cast<int>(Qt::TextWordWrap);
        painter->drawText(rect.adjusted(8, 8, -8, -8), flags, graph_error_message(result->error()));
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

auto GraphWidget::drawCurves(QPainter* painter, sampler_t::plot_t const& plot) -> void
{
    auto derivative_pen = QPen{Qt::magenta, 0.0};
    derivative_pen.setWidthF(1.6);
    derivative_pen.setCosmetic(true);
    painter->setPen(derivative_pen);
    painter->drawPolyline(plot.derivative_points);

    auto function_pen = QPen{Qt::cyan, 0.0};
    function_pen.setWidthF(2.1);
    function_pen.setCosmetic(true);
    painter->setPen(function_pen);
    painter->drawPolyline(plot.function_points);
}

auto GraphWidget::updateCurves() -> void
{
    if (!window() || !curve_ || dpi_ == 0)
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

    sampler_.update(*curve_, domain_.left(), domain_.width(), count);
}

auto GraphWidget::on_curve_changed() -> void
{
    updateCurves();
    update();
}

} // namespace crv
