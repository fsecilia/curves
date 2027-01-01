// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "legend_renderer.hpp"
#include <crv/test/test.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QImage>
#include <vector>

namespace crv {
namespace {

struct legend_renderer_test_t : Test
{
    test_app_t const& test_app = test_app_t::instance();

    QRectF const screen{0.0, 0.0, 640.0, 480.0};
    QColor const background{Qt::black};
    QImage image{640, 480, QImage::Format_RGB32};
    std::vector<legend_entry_t> const entries{{"short", Qt::cyan}, {"much longer", Qt::magenta}};
    legend_renderer_t const sut{};

    legend_renderer_test_t() { image.fill(background); }

    // draws the entries, and finds their area in the font that they were drawn in
    auto draw(std::span<legend_entry_t const> drawn) -> QRectF
    {
        auto painter = QPainter{&image};
        sut.draw(&painter, screen, drawn);
        return sut.area(QFontMetricsF{painter.font(), &image}, screen, drawn);
    }

    auto contains_color(QRectF const& area, QColor const& color) const -> bool
    {
        auto const pixels = area.toAlignedRect();
        for (auto y = pixels.top(); y <= pixels.bottom(); ++y)
        {
            for (auto x = pixels.left(); x <= pixels.right(); ++x)
            {
                if (image.pixelColor(x, y) == color) return true;
            }
        }
        return false;
    }
};

TEST_F(legend_renderer_test_t, covers_only_right_half_of_screen)
{
    auto const area = draw(entries);

    EXPECT_TRUE(screen.contains(area));
    EXPECT_GT(area.left(), screen.center().x());
}

TEST_F(legend_renderer_test_t, grows_with_each_entry)
{
    EXPECT_GT(draw(entries).height(), draw(std::span{entries}.first(1)).height());
}

TEST_F(legend_renderer_test_t, is_as_wide_as_its_longest_label)
{
    EXPECT_GT(draw(entries).width(), draw(std::span{entries}.first(1)).width());
}

TEST_F(legend_renderer_test_t, shows_color_of_each_entry)
{
    auto const area = draw(entries);

    for (auto const& entry : entries) EXPECT_TRUE(contains_color(area, entry.color)) << entry.label.toStdString();
}

} // namespace
} // namespace crv
