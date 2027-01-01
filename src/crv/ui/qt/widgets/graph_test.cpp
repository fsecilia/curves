// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph.hpp"
#include <crv/i18n.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/test/test.hpp>
#include <crv/tuple.hpp>
#include <crv/ui/qt/curve_preview_construction.hpp>
#include <crv/ui/qt/quality_report_message.hpp>
#include <crv/ui/qt/status_message_markup.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QQuickWindow>
#include <QtTest/QSignalSpy>
#include <cmath>
#include <cstddef>
#include <gmock/gmock.h>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace crv {
namespace {

struct graph_test_t : Test
{
    using retained_target_t = qt::retained_target_t;
    using previewed_target_t = qt::previewed_target_t;
    using scalar_t = retained_target_t::scalar_t;
    using sampler_t = ui::graph_sampler_t<scalar_t, QPolygonF>;
    using plot_t = sampler_t::plot_t;

    static constexpr auto graph_width = 1920;
    static constexpr auto graph_height = 1080;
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

    // samples lines through the origin, so that both traces of every target can be told apart
    struct stub_target_t : retained_target_t
    {
        scalar_t slope = 1;
        std::optional<integration_report_t> report;
        std::vector<scalar_t> points;

        auto sample_traces(std::span<scalar_t const> coordinates) const -> sampling_result_t override
        {
            auto result = std::vector<sample_t>{};
            for (auto const x : coordinates)
            {
                result.push_back({.gain = slope * x,
                    .differential_sensitivity = 2 * slope * x,
                    .transfer_elasticity = std::nullopt});
            }
            return result;
        }

        auto compile_gain(gain_t&) const -> gain_result_t override
        {
            throw std::runtime_error{"a preview must not compile a gain"};
        }

        auto domain_end() const noexcept -> scalar_t override { return 256; }
        auto first_query() const noexcept -> scalar_t override { return 0; }
        auto critical_points() const noexcept -> std::vector<scalar_t> const& override { return points; }
        auto integration() const noexcept -> std::optional<integration_report_t> const& override { return report; }
    };

    static auto create_target(scalar_t slope) -> previewed_target_t
    {
        auto result = std::make_shared<stub_target_t>();
        result->slope = slope;
        return previewed_target_t{std::move(result)};
    }

    previewed_target_t const target = create_target(1);
    previewed_target_t const other_target = create_target(3);
    qt::curve_preview_failure_t const failure{"failure"};
    qt::curve_preview_failure_t const other_failure{"other failure"};

    QQuickWindow window;
    GraphWidget graph;

    graph_test_t()
    {
        attach();
        graph.setSize({graph_width, graph_height});
        graph.setDpi(dpi);
    }

    auto attach() -> void { graph.setParentItem(window.contentItem()); }
    auto detach() -> void { graph.setParentItem(nullptr); }
    auto publish(qt::curve_preview_t const& next) -> void { graph.setPreview(qt::pack_curve_preview(next)); }

    // gives the domain a width that no samples can span, which fails sampling for any target
    auto make_domain_unrepresentable() -> void
    {
        graph.setDomain({0.0, 0.0, std::numeric_limits<scalar_t>::infinity(), 15.0});
    }

    auto paint() -> void
    {
        auto painter = QPainter{&canvas};
        graph.paint(&painter);
    }

    auto expect_grid() -> void { EXPECT_CALL(mock_canvas, text(_)).Times(AtLeast(1)); }

    // the strict mock rejects any trace, and there is nothing for a legend to name
    auto expect_empty_grid() -> void
    {
        expect_grid();
        EXPECT_CALL(mock_canvas, text("Gain")).Times(0);
        EXPECT_CALL(mock_canvas, text("Sensitivity")).Times(0);
    }

    auto expect_legend() -> void
    {
        EXPECT_CALL(mock_canvas, text("Gain"));
        EXPECT_CALL(mock_canvas, text("Sensitivity"));
    }

    static auto dpi_request() -> QString
    {
        return qt::status_message_markup(qt::status_source_t::graph, {.text = "Enter mouse DPI to continue."});
    }

    static auto preview_failure(QString const& detail) -> QString
    {
        return qt::status_message_markup(qt::status_source_t::preview,
            {.text = "Curve preview unavailable: " + detail, .severity = qt::status_severity_t::error});
    }

    static auto sampling_failure(QString const& text) -> QString
    {
        return qt::status_message_markup(
            qt::status_source_t::graph, {.text = text, .severity = qt::status_severity_t::error});
    }

    QString const unrepresentable = sampling_failure("Graph sampling range is not representable.");

    auto expect_target(previewed_target_t const& expected) -> void
    {
        auto sampler = sampler_t{};
        auto const domain = graph.domain();
        auto const sample_count = std::round(graph.width() * window.effectiveDevicePixelRatio());
        sampler.update(*expected,
            {.left = domain.left(), .width = domain.width(), .sample_count = static_cast<int_t>(sample_count)});
        ASSERT_TRUE(sampler.result() && *sampler.result());
        auto const& plot = **sampler.result().value();
        ASSERT_FALSE(plot.gain_points.empty());

        expect_grid();
        expect_legend();
        InSequence sequence;
        EXPECT_CALL(mock_canvas, polyline(plot.differential_sensitivity_points));
        EXPECT_CALL(mock_canvas, polyline(plot.gain_points));
    }
};

//
// target
//

TEST_F(graph_test_t, initially_paints_empty_grid)
{
    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, paints_traces_of_published_target)
{
    publish({target});

    expect_target(target);
    paint();
}

TEST_F(graph_test_t, paints_traces_of_replacement_target)
{
    publish({target});
    publish({other_target});

    expect_target(other_target);
    paint();
}

TEST_F(graph_test_t, resamples_target_when_resized)
{
    publish({target});
    graph.setSize({graph_width / 2.0, graph_height});

    expect_target(target);
    paint();
}

TEST_F(graph_test_t, resamples_target_when_panned)
{
    publish({target});
    graph.pan({-graph_width / 4.0, 0.0});

    expect_target(target);
    paint();
}

TEST_F(graph_test_t, discards_samples_when_detached)
{
    publish({target});
    detach();

    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, resamples_target_when_reattached)
{
    publish({target});
    detach();
    attach();

    expect_target(target);
    paint();
}

//
// missing dpi
//

TEST_F(graph_test_t, new_graph_requests_dpi)
{
    EXPECT_EQ(GraphWidget{}.status_markup(), dpi_request());
}

TEST_F(graph_test_t, requests_missing_dpi)
{
    publish({target});
    graph.setDpi(0);

    EXPECT_EQ(graph.status_markup(), dpi_request());
}

// the strict mock rejects text and traces
TEST_F(graph_test_t, paints_nothing_without_dpi)
{
    publish({target});
    graph.setDpi(0);

    paint();
}

TEST_F(graph_test_t, withdraws_request_once_dpi_is_entered)
{
    graph.setDpi(0);
    publish({target});
    graph.setDpi(dpi);

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_test_t, paints_traces_once_dpi_is_entered)
{
    graph.setDpi(0);
    publish({target});
    graph.setDpi(dpi);

    expect_target(target);
    paint();
}

//
// sampling failure
//

TEST_F(graph_test_t, reports_sampling_failure)
{
    publish({target});
    make_domain_unrepresentable();

    EXPECT_EQ(graph.status_markup(), unrepresentable);
}

TEST_F(graph_test_t, paints_nothing_after_sampling_failure)
{
    publish({target});
    make_domain_unrepresentable();

    paint();
}

TEST_F(graph_test_t, withdraws_sampling_failure_once_recovered)
{
    auto const domain = graph.domain();
    publish({target});
    make_domain_unrepresentable();
    graph.setDomain(domain);

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_test_t, withdraws_sampling_failure_when_detached)
{
    publish({target});
    make_domain_unrepresentable();
    detach();

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_test_t, recovers_from_sampling_failure)
{
    auto const domain = graph.domain();
    publish({target});
    make_domain_unrepresentable();
    graph.setDomain(domain);

    expect_target(target);
    paint();
}

//
// absent preview
//

TEST_F(graph_test_t, absent_preview_discards_painted_samples)
{
    publish({target});
    publish({});

    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, empty_variant_discards_painted_samples)
{
    publish({target});
    graph.setPreview({});

    expect_empty_grid();
    paint();
}

// Without a target, no sampling failure keeps the grid from being painted here.
TEST_F(graph_test_t, absent_preview_paints_grid_in_unrepresentable_domain)
{
    make_domain_unrepresentable();

    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, paints_traces_after_absent_preview)
{
    publish({});
    publish({target});

    expect_target(target);
    paint();
}

//
// construction failure
//

TEST_F(graph_test_t, construction_failure_replaces_target)
{
    publish({target});
    publish({failure});

    EXPECT_EQ(graph.status_markup(), preview_failure("failure"));
}

TEST_F(graph_test_t, paints_nothing_after_construction_failure)
{
    publish({target});
    publish({failure});

    paint();
}

TEST_F(graph_test_t, construction_failure_replaces_earlier_failure)
{
    publish({failure});
    publish({other_failure});

    EXPECT_EQ(graph.status_markup(), preview_failure("other failure"));
}

TEST_F(graph_test_t, target_replaces_construction_failure)
{
    publish({failure});
    publish({target});

    expect_target(target);
    paint();
}

TEST_F(graph_test_t, target_withdraws_construction_failure)
{
    publish({failure});
    publish({target});

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_test_t, absent_preview_withdraws_construction_failure)
{
    publish({failure});
    publish({});

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_test_t, absent_preview_replaces_construction_failure)
{
    publish({failure});
    publish({});

    expect_empty_grid();
    paint();
}

TEST_F(graph_test_t, construction_failure_replaces_sampling_failure)
{
    publish({target});
    make_domain_unrepresentable();
    publish({failure});

    EXPECT_EQ(graph.status_markup(), preview_failure("failure"));
}

TEST_F(graph_test_t, sampling_failure_is_reported_after_construction_recovers)
{
    publish({failure});
    make_domain_unrepresentable();
    publish({target});

    EXPECT_EQ(graph.status_markup(), unrepresentable);
}

TEST_F(graph_test_t, requests_missing_dpi_before_reporting_construction_failure)
{
    publish({failure});
    graph.setDpi(0);

    EXPECT_EQ(graph.status_markup(), dpi_request());
}

TEST_F(graph_test_t, reports_construction_failure_once_dpi_is_entered)
{
    publish({failure});
    graph.setDpi(0);
    graph.setDpi(dpi);

    EXPECT_EQ(graph.status_markup(), preview_failure("failure"));
}

TEST_F(graph_test_t, unexpected_variant_replaces_target_with_failure)
{
    publish({target});
    graph.setPreview(17);

    EXPECT_EQ(graph.status_markup(), preview_failure("The preview received a value of unexpected type int."));
}

TEST_F(graph_test_t, publication_notifies_once)
{
    auto spy_preview = QSignalSpy{&graph, &GraphWidget::previewChanged};
    publish({failure});

    EXPECT_EQ(spy_preview.count(), 1);
}

//
// status notification and placement
//

TEST_F(graph_test_t, changed_status_notifies_once)
{
    auto spy = QSignalSpy{&graph, &GraphWidget::statusMarkupChanged};
    publish({failure});

    EXPECT_EQ(spy.count(), 1);
}

// a notification would reset the user's selection
TEST_F(graph_test_t, panning_does_not_notify_of_unchanged_status)
{
    publish({failure});
    auto spy = QSignalSpy{&graph, &GraphWidget::statusMarkupChanged};
    graph.pan({-50.0, 25.0});

    EXPECT_EQ(spy.count(), 0);
}

TEST_F(graph_test_t, status_area_is_inside_graph)
{
    EXPECT_TRUE(graph.boundingRect().contains(graph.status_area()));
}

TEST_F(graph_test_t, status_area_is_below_legend)
{
    legend_entry_t const entries[] = {{"Gain", Qt::cyan}, {"Sensitivity", Qt::magenta}};
    auto const legend = legend_renderer_t{}.area(QFontMetricsF{QFont{}}, graph.boundingRect(), entries);

    EXPECT_GT(graph.status_area().top(), legend.bottom());
}

TEST_F(graph_test_t, resizing_notifies_of_status_area)
{
    auto spy = QSignalSpy{&graph, &GraphWidget::statusAreaChanged};
    graph.setSize({graph_width / 2.0, graph_height});

    EXPECT_EQ(spy.count(), 1);
}

//
// viewports and the assessed domain
//

struct graph_viewport_case_t
{
    char const* name;
    QRectF domain;
};

struct graph_visible_domain_test_t : graph_test_t, WithParamInterface<graph_viewport_case_t>
{};

TEST_P(graph_visible_domain_test_t, paints_assessed_part_of_target)
{
    publish({target});
    graph.setDomain(GetParam().domain);

    expect_target(target);
    paint();
}

graph_viewport_case_t const visible_domain_cases[] = {
    {"across_origin", {-5.0, 0.0, 15.0, 15.0}},
    {"across_domain_end", {250.0, 0.0, 15.0, 15.0}},
    {"across_both", {-100.0, 0.0, 1000.0, 15.0}},
    {"far_across_both", {-1e300, 0.0, 2e300, 15.0}},
};
INSTANTIATE_TEST_SUITE_P(viewports, graph_visible_domain_test_t, ValuesIn(visible_domain_cases),
    test_name_generator_t<graph_viewport_case_t>{});

struct graph_invisible_domain_test_t : graph_test_t, WithParamInterface<graph_viewport_case_t>
{};

// the strict mock rejects traces, and the legend shows that this is not an absent preview
TEST_P(graph_invisible_domain_test_t, paints_labeled_grid_without_traces)
{
    publish({target});
    graph.setDomain(GetParam().domain);

    expect_grid();
    expect_legend();
    paint();
}

TEST_P(graph_invisible_domain_test_t, traces_return_with_the_domain)
{
    auto const domain = graph.domain();
    publish({target});
    graph.setDomain(GetParam().domain);
    graph.setDomain(domain);

    expect_target(target);
    paint();
}

graph_viewport_case_t const invisible_domain_cases[] = {
    {"before_origin", {-50.0, 0.0, 15.0, 15.0}},
    {"after_domain_end", {300.0, 0.0, 15.0, 15.0}},
    {"far_before_origin", {-1e300, 0.0, 15.0, 15.0}},
    {"far_after_domain_end", {1e300, 0.0, 15.0, 15.0}},
};
INSTANTIATE_TEST_SUITE_P(viewports, graph_invisible_domain_test_t, ValuesIn(invisible_domain_cases),
    test_name_generator_t<graph_viewport_case_t>{});

//
// production targets
//

struct graph_production_target_test_t : graph_test_t
{
    model::curves_t curves;

    // sampling a sensitivity is slow in debug builds, and a narrow graph needs few samples
    graph_production_target_test_t() { graph.setSize({64, graph_height}); }

    auto author(model::curve_id_t id, curves::curve_interpretation_t interpretation) -> void
    {
        curves.active.value(id);
        edit([&](auto& config) { config.interpretation.value(interpretation); });
    }

    auto edit(auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    // builds a target apart from any preview
    auto build() const -> previewed_target_t
    {
        return previewed_target_t{
            pipeline::configuration::retained_target_composition_t::create_builder()(curves).value()};
    }
};

struct graph_registered_curve_test_t : graph_production_target_test_t,
                                       WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t>>
{
    graph_registered_curve_test_t() { author(std::get<0>(GetParam()), std::get<1>(GetParam())); }
};

TEST_P(graph_registered_curve_test_t, paints_traces_of_authored_config)
{
    publish(qt::create_curve_preview(curves));

    expect_target(build());
    paint();
}

TEST_P(graph_registered_curve_test_t, paints_traces_of_edited_shaping)
{
    publish(qt::create_curve_preview(curves));
    edit([](auto& config) { config.common.scale.output.value(3.0); });
    publish(qt::create_curve_preview(curves));

    expect_target(build());
    paint();
}

TEST_P(graph_registered_curve_test_t, paints_traces_of_changed_interpretation)
{
    using enum curves::curve_interpretation_t;
    publish(qt::create_curve_preview(curves));
    edit([](auto& config) { config.interpretation.value(config.interpretation.value() == gain ? sensitivity : gain); });
    publish(qt::create_curve_preview(curves));

    expect_target(build());
    paint();
}

INSTANTIATE_TEST_SUITE_P(curves, graph_registered_curve_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update graph_registered_curve_test_t");

// The gain of this curve is too large for the runtime format, so no spline fits it.
TEST_F(graph_production_target_test_t, paints_target_that_cannot_be_compiled)
{
    curves.active.value(model::curve_id_t::log_normal);
    auto& config = std::get<1>(curves.configs);
    config.common.scale.output.value(2.0);
    config.specific.baseline.value(0.0);
    config.specific.limit.value(1000.0);
    config.specific.max_accel.value(1000.0);
    auto gain = retained_target_t::gain_t{};
    ASSERT_FALSE(build()->compile_gain(gain));
    publish(qt::create_curve_preview(curves));

    expect_target(build());
    paint();
}

// Both traces reach the painter in graph coordinates, so nothing between them and the target has cut off the overshoot.
TEST_F(graph_production_target_test_t, paints_differential_sensitivity_above_limit_of_gain)
{
    author(model::curve_id_t::smooth_gain, curves::curve_interpretation_t::gain);
    auto const limit = std::get<2>(curves.configs).specific.g_f.value();
    publish(qt::create_curve_preview(curves));

    auto const find_max = [](QPolygonF const& trace) { return trace.boundingRect().bottom(); };
    expect_grid();
    expect_legend();
    InSequence sequence;
    EXPECT_CALL(mock_canvas, polyline(ResultOf(find_max, Gt(limit))));
    EXPECT_CALL(mock_canvas, polyline(ResultOf(find_max, Lt(limit))));
    paint();
}

//
// injected targets
//

struct graph_injected_target_test_t : graph_test_t
{
    using sampling_error_t = retained_target_t::sampling_error_t;
    using evaluation_error_t = retained_target_t::evaluation_error_t;
    using sampling_result_t = retained_target_t::sampling_result_t;
    using integration_report_t = retained_target_t::integration_report_t;
    using integration_error_t = retained_target_t::integration_error_t;

    struct mock_target_t : stub_target_t
    {
        MOCK_METHOD(sampling_result_t, sample_traces, (std::span<scalar_t const>), (const, override));

        // samples as the stub does
        auto sample()
        {
            return [this](std::span<scalar_t const> coordinates) { return stub_target_t::sample_traces(coordinates); };
        }
    };
    std::shared_ptr<StrictMock<mock_target_t>> const mock_target = std::make_shared<StrictMock<mock_target_t>>();

    static auto curve_failure() -> sampling_result_t
    {
        return std::unexpected{sampling_error_t{
            .detail = evaluation_error_t{.detail
                = shaping::curve_evaluation_diagnostic_t<scalar_t>{.reason = shaping::curve_evaluation_error_t::nan,
                    .operation = shaping::curve_evaluation_operation_t::evaluation,
                    .coordinate = 2.5}}}};
    }

    auto publish_mock() -> void { publish({previewed_target_t{mock_target}}); }

    // reports a gain error that integration stopped too early to reduce
    auto limit_integration(scalar_t error) -> void
    {
        mock_target->report = integration_report_t{.achieved_error = 1,
            .max_error = 1,
            .refinement_limited = true,
            .limited_gain_error = integration_error_t{.error = error, .coordinate = 3}};
    }

    static auto integration_warning(scalar_t error) -> QString
    {
        return qt::status_message_markup(qt::status_source_t::preview,
            {.text
                = qt::integration_error_message({.error = error, .coordinate = 3}, retained_target_t::gain_tolerance),
                .severity = qt::status_severity_t::warning});
    }

    auto expect_traces() -> void
    {
        expect_grid();
        expect_legend();
        EXPECT_CALL(mock_canvas, polyline(_)).WillRepeatedly(Return());
    }
};

// the stub throws if a spline is compiled
TEST_F(graph_injected_target_test_t, publication_samples_one_batch)
{
    EXPECT_CALL(*mock_target, sample_traces(SizeIs(graph_width + 1))).WillOnce(mock_target->sample());
    publish_mock();
}

TEST_F(graph_injected_target_test_t, repainting_does_not_sample)
{
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();

    expect_traces();
    paint();
    expect_traces();
    paint();
}

TEST_F(graph_injected_target_test_t, viewport_outside_domain_does_not_sample)
{
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();
    graph.setDomain({300.0, 0.0, 15.0, 15.0});
}

TEST_F(graph_injected_target_test_t, paints_nothing_after_evaluation_failure)
{
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample()).WillOnce(Return(curve_failure()));
    publish_mock();
    graph.pan({-50.0, 0.0});

    paint();
}

TEST_F(graph_injected_target_test_t, reports_evaluation_failure)
{
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(Return(curve_failure()));
    publish_mock();

    EXPECT_EQ(graph.status_markup(),
        sampling_failure("The curve could not be sampled.\nCurve evaluation failed at input 2.5: Not a number."));
}

TEST_F(graph_injected_target_test_t, evaluation_failure_of_integrated_curve_does_not_claim_its_input_was_sampled)
{
    mock_target->report = integration_report_t{};
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(Return(curve_failure()));
    publish_mock();

    EXPECT_EQ(graph.status_markup(),
        sampling_failure("The curve could not be sampled.\nCurve evaluation failed at input 2.5: Not a number.\n"
                         "This input may come from integrating the curve, not from the graph."));
}

TEST_F(graph_injected_target_test_t, same_target_recovers_from_evaluation_failure)
{
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(Return(curve_failure())).WillOnce(mock_target->sample());
    publish_mock();
    graph.pan({-50.0, 0.0});

    expect_traces();
    paint();
}

//
// integration warning
//

TEST_F(graph_injected_target_test_t, warns_of_integration_that_misses_tolerance)
{
    limit_integration(0.5);
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();

    EXPECT_EQ(graph.status_markup(), integration_warning(0.5));
}

TEST_F(graph_injected_target_test_t, does_not_warn_of_integration_limited_within_tolerance)
{
    limit_integration(retained_target_t::gain_tolerance);
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();

    EXPECT_EQ(graph.status_markup(), "");
}

TEST_F(graph_injected_target_test_t, paints_traces_of_target_with_integration_warning)
{
    limit_integration(0.5);
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();

    expect_grid();
    expect_legend();
    EXPECT_CALL(mock_canvas, polyline(_)).Times(2);
    EXPECT_CALL(mock_canvas, text(HasSubstr("integrat"))).Times(0);
    paint();
}

TEST_F(graph_injected_target_test_t, integration_warning_survives_panning)
{
    limit_integration(0.5);
    EXPECT_CALL(*mock_target, sample_traces).WillRepeatedly(mock_target->sample());
    publish_mock();
    graph.pan({-50.0, 0.0});

    EXPECT_EQ(graph.status_markup(), integration_warning(0.5));
}

TEST_F(graph_injected_target_test_t, sampling_failure_does_not_hide_integration_warning)
{
    limit_integration(0.5);
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();
    make_domain_unrepresentable();

    EXPECT_EQ(graph.status_markup(), unrepresentable + integration_warning(0.5));
}

TEST_F(graph_injected_target_test_t, replacement_target_withdraws_integration_warning)
{
    limit_integration(0.5);
    EXPECT_CALL(*mock_target, sample_traces).WillOnce(mock_target->sample());
    publish_mock();
    publish({target});

    EXPECT_EQ(graph.status_markup(), "");
}

//
// updates while no target is available
//

struct graph_update_case_t
{
    char const* name;
    void (*update)(graph_test_t& fixture);
};

struct graph_update_test_t : graph_test_t, WithParamInterface<graph_update_case_t>
{
    auto update() -> void { GetParam().update(*this); }
};

TEST_P(graph_update_test_t, absent_preview_keeps_empty_grid)
{
    publish({target});
    publish({});
    update();

    expect_empty_grid();
    paint();
}

TEST_P(graph_update_test_t, construction_failure_keeps_diagnostic)
{
    publish({target});
    publish({failure});
    update();

    EXPECT_EQ(graph.status_markup(), preview_failure("failure"));
}

TEST_P(graph_update_test_t, recovered_target_is_sampled_for_updated_graph)
{
    publish({failure});
    update();
    publish({target});

    expect_target(target);
    paint();
}

TEST_P(graph_update_test_t, target_is_shared_rather_than_rebuilt)
{
    publish({target});
    update();

    EXPECT_EQ(qt::unpack_curve_preview(graph.preview()).target(), &*target);
}

graph_update_case_t const graph_update_cases[] = {
    {"resize",
        [](graph_test_t& fixture) {
            fixture.graph.setSize({graph_test_t::graph_width * 2, graph_test_t::graph_height / 2});
        }},
    {"collapse_and_restore",
        [](graph_test_t& fixture) {
            fixture.graph.setSize({0, 0});
            fixture.graph.setSize({graph_test_t::graph_width * 2, graph_test_t::graph_height / 2});
        }},
    {"pan", [](graph_test_t& fixture) { fixture.graph.pan({-50.0, 25.0}); }},
    {"zoom_in", [](graph_test_t& fixture) { fixture.graph.zoom({0.0, 120.0}, {100.0, 100.0}); }},
    {"zoom_out", [](graph_test_t& fixture) { fixture.graph.zoom({0.0, -120.0}, {100.0, 100.0}); }},
    {"change_dpi", [](graph_test_t& fixture) { fixture.graph.setDpi(1600); }},
    {"clear_and_restore_dpi",
        [](graph_test_t& fixture) {
            fixture.graph.setDpi(0);
            fixture.graph.setDpi(graph_test_t::dpi);
        }},
    {"change_device_pixel_ratio",
        [](graph_test_t& fixture) { fixture.graph.itemChange(QQuickItem::ItemDevicePixelRatioHasChanged, 2.0); }},
    {"detach_and_reattach",
        [](graph_test_t& fixture) {
            fixture.detach();
            fixture.attach();
        }},
};
INSTANTIATE_TEST_SUITE_P(
    updates, graph_update_test_t, ValuesIn(graph_update_cases), test_name_generator_t<graph_update_case_t>{});

} // namespace
} // namespace crv
