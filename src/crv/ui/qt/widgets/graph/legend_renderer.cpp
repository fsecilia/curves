// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "legend_renderer.hpp"
#include <algorithm>

namespace crv {

namespace {

constexpr auto margin = 8.0;
constexpr auto padding = 6.0;
constexpr auto swatch_width = 18.0;

} // namespace

auto legend_renderer_t::area(
    QFontMetricsF const& metrics, QRectF const& screen_rect, std::span<legend_entry_t const> entries) const -> QRectF
{
    auto label_width = 0.0;
    for (auto const& entry : entries) label_width = std::max(label_width, metrics.horizontalAdvance(entry.label));

    auto const width = swatch_width + label_width + 3 * padding;
    auto const height = static_cast<qreal>(entries.size()) * metrics.height() + 2 * padding;
    return {screen_rect.right() - margin - width, screen_rect.top() + margin, width, height};
}

auto legend_renderer_t::draw(
    QPainter* painter, QRectF const& screen_rect, std::span<legend_entry_t const> entries) const -> void
{
    painter->save();

    auto const metrics = QFontMetricsF{painter->font(), painter->device()};
    auto const line_height = metrics.height();
    auto const area = this->area(metrics, screen_rect, entries);

    // keep the labels readable where a trace passes behind them
    painter->fillRect(area, QColor{30, 30, 30, 210});

    auto top = area.top() + padding;
    for (auto const& entry : entries)
    {
        auto swatch_pen = QPen{entry.color, 2.1};
        swatch_pen.setCosmetic(true);
        painter->setPen(swatch_pen);
        auto const swatch_y = top + line_height / 2;
        auto const swatch_left = area.left() + padding;
        painter->drawLine(QPointF{swatch_left, swatch_y}, QPointF{swatch_left + swatch_width, swatch_y});

        painter->setPen(QColor{255, 255, 255, 220});
        auto const label_left = swatch_left + swatch_width + padding;
        painter->drawText(QRectF{label_left, top, area.right() - label_left, line_height},
            static_cast<int>(Qt::AlignLeft) | static_cast<int>(Qt::AlignVCenter) | static_cast<int>(Qt::TextDontClip),
            entry.label);
        top += line_height;
    }

    painter->restore();
}

} // namespace crv
