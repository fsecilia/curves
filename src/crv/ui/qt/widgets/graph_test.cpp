// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph.hpp"
#include <crv/i18n.hpp>
#include <crv/model/curves/curves.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QQuickWindow>
#include <gmock/gmock.h>
#include <string>

namespace crv {
namespace {

struct graph_test_t : Test
{
    using composed_curve_t = GraphWidget::composed_curve_t;
    using scalar_t = float_t;
    using sampler_t = ui::graph_sampler_t<scalar_t, QPolygonF>;
    using plot_t = sampler_t::plot_t;

    static constexpr auto graph_width = 640;
    static constexpr auto graph_height = 480;
    static constexpr auto dpi = 800;

    // receives the text and polylines that reach the paint engine
    struct mock_canvas_t
    {
        virtual ~mock_canvas_t() = default;
        MOCK_METHOD(void, text, (std::string));
        MOCK_METHOD(void, polyline, (QPolygonF));
    };
    StrictMock<mock_canvas_t> mock_canvas;

    // forwards text and polylines to the mock and ignores background fills and grid lines
    //
    // Supporting every feature makes the painter pass polylines in curve coordinates instead of transforming them.
    struct canvas_engine_t : QPaintEngine
    {
        mock_canvas_t* mock;

        explicit canvas_engine_t(mock_canvas_t* mock) : QPaintEngine{AllFeatures}, mock{mock} {}

        auto begin(QPaintDevice*) -> bool override { return true; }
        auto end() -> bool override { return true; }
        auto type() const -> Type override { return User; }
        auto updateState(QPaintEngineState const&) -> void override {}
        auto drawPixmap(QRectF const&, QPixmap const&, QRectF const&) -> void override {}
        auto drawRects(QRectF const*, int) -> void override {}
        auto drawLines(QLineF const*, int) -> void override {}
        auto drawPolygon(QPointF const* points, int count, PolygonDrawMode) -> void override
        {
            mock->polyline(QPolygonF{QList<QPointF>{points, points + count}});
        }
        auto drawTextItem(QPointF const&, QTextItem const& item) -> void override
        {
            mock->text(item.text().toStdString());
        }
    };

    // adapts the paint engine to a device
    struct canvas_t : QPaintDevice
    {
        mutable canvas_engine_t engine;

        explicit canvas_t(mock_canvas_t* mock) : engine{mock} {}

        auto paintEngine() const -> QPaintEngine* override { return &engine; }
        auto metric(PaintDeviceMetric metric) const -> int override
        {
            switch (metric)
            {
                case PdmWidth: return graph_width;
                case PdmHeight: return graph_height;
                case PdmDpiX:
                case PdmDpiY:
                case PdmPhysicalDpiX:
                case PdmPhysicalDpiY: return 96;
                case PdmDevicePixelRatio: return 1;
                case PdmDevicePixelRatioScaled: return static_cast<int>(devicePixelRatioFScale());
                default: return QPaintDevice::metric(metric);
            }
        }
    };
    canvas_t canvas{&mock_canvas};

    test_app_t const& test_app = test_app_t::instance();
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    composed_curve_t const curve = create_curve(1.5);
    composed_curve_t const other_curve = create_curve(3.0);

    QQuickWindow window;
    GraphWidget graph;

    graph_test_t()
    {
        attach();
        graph.setSize({graph_width, graph_height});
        graph.setDpi(dpi);
    }

    static auto create_curve(scalar_t motivity) -> composed_curve_t
    {
        auto config = model::curves::synchronous_config_t{};
        config.motivity.value(motivity);
        return model::curves::create_composed_curve<scalar_t>(config);
    }

    auto attach() -> void { graph.setParentItem(window.contentItem()); }
    auto detach() -> void { graph.setParentItem(nullptr); }
    auto publish(composed_curve_t const& next) -> void { graph.setCurve(qt::pack_curve(next)); }

    // moves the domain where consecutive samples cannot be indexed, which fails sampling for any curve
    auto make_domain_unrepresentable() -> void { graph.setDomain({1e300, 0.0, 15.0, 15.0}); }

    auto paint() -> void
    {
        auto painter = QPainter{&canvas};
        graph.paint(&painter);
    }

    // the grid labels its ticks but draws no polylines, so the strict mock rejects any curve
    auto expect_empty_grid() -> void { EXPECT_CALL(mock_canvas, text(_)).Times(AtLeast(1)); }

    // the strict mock rejects the grid labels and curves that must not accompany a message
    auto expect_message(std::string const& message) -> void { EXPECT_CALL(mock_canvas, text(message)); }

    auto expect_curve(composed_curve_t const& expected) -> void
    {
        auto sampler = sampler_t{};
        auto const domain = graph.domain();
        sampler.update(expected, domain.left(), domain.width(), static_cast<int_t>(graph.width()));
        ASSERT_TRUE(sampler.result() && *sampler.result());
        auto const& plot = **sampler.result().value();

        expect_empty_grid();
        InSequence sequence;
        EXPECT_CALL(mock_canvas, polyline(plot.derivative_points));
        EXPECT_CALL(mock_canvas, polyline(plot.function_points));
    }
};

//
// curve
//

TEST_F(graph_test_t, initially_paints_empty_grid)
{
    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, paints_published_curve)
{
    publish(curve);

    expect_curve(curve);
    paint();
}

TEST_F(graph_test_t, paints_replacement_curve)
{
    publish(curve);
    publish(other_curve);

    expect_curve(other_curve);
    paint();
}

TEST_F(graph_test_t, resamples_curve_when_resized)
{
    publish(curve);
    graph.setSize({graph_width / 2.0, graph_height});

    expect_curve(curve);
    paint();
}

TEST_F(graph_test_t, resamples_curve_when_panned)
{
    publish(curve);
    graph.pan({-graph_width / 4.0, 0.0});

    expect_curve(curve);
    paint();
}

TEST_F(graph_test_t, discards_samples_when_detached)
{
    publish(curve);
    detach();

    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, resamples_curve_when_reattached)
{
    publish(curve);
    detach();
    attach();

    expect_curve(curve);
    paint();
}

//
// missing dpi
//

TEST_F(graph_test_t, requests_missing_dpi_instead_of_painting_curve)
{
    publish(curve);
    graph.setDpi(0);

    expect_message("Enter mouse DPI to continue.");
    paint();
}

TEST_F(graph_test_t, paints_curve_once_dpi_is_entered)
{
    graph.setDpi(0);
    publish(curve);
    graph.setDpi(dpi);

    expect_curve(curve);
    paint();
}

//
// sampling failure
//

TEST_F(graph_test_t, reports_sampling_failure_instead_of_painting_curve)
{
    publish(curve);
    make_domain_unrepresentable();

    expect_message("Graph sampling range is not representable.");
    paint();
}

TEST_F(graph_test_t, recovers_from_sampling_failure)
{
    auto const domain = graph.domain();
    publish(curve);
    make_domain_unrepresentable();
    graph.setDomain(domain);

    expect_curve(curve);
    paint();
}

} // namespace
} // namespace crv
