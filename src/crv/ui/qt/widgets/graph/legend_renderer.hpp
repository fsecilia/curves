// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/qt/lib.hpp>
#include <QColor>
#include <QFontMetricsF>
#include <QPainter>
#include <QRectF>
#include <QString>
#include <span>

namespace crv {

/// names a trace by the color that it is drawn in
struct legend_entry_t
{
    QString label;
    QColor color;
};

/// labels traces in the top right corner of a graph
class qt_ui_api legend_renderer_t
{
public:
    /// finds the area that the legend covers when it is drawn in a font with these metrics
    auto area(QFontMetricsF const& metrics, QRectF const& screen_rect, std::span<legend_entry_t const> entries) const
        -> QRectF;

    /// draws entries from top to bottom, over whatever is already there
    auto draw(QPainter* painter, QRectF const& screen_rect, std::span<legend_entry_t const> entries) const -> void;
};

} // namespace crv
