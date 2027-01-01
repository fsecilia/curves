// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises the graph and its status messages together, as the application loads them
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph.hpp"
#include <crv/i18n.hpp>
#include <crv/model/config.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/hierarchical_inspector.hpp>
#include <crv/ui/qt/command/stack_adapter.hpp>
#include <crv/ui/qt/curve_preview_construction.hpp>
#include <crv/ui/qt/curve_preview_model.hpp>
#include <crv/ui/qt/property_model.hpp>
#include <crv/ui/qt/status_message_markup.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlPropertyMap>
#include <QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <gmock/gmock.h>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace crv {
namespace {

struct graph_view_integration_test_t : Test
{
    using source_t = qt::status_source_t;
    using severity_t = qt::status_severity_t;

    // No registered curve is known to miss the integration tolerance, so this stands in for one that does.
    struct limited_target_t : qt::retained_target_t
    {
        std::vector<scalar_t> const points;
        std::optional<integration_report_t> const report{integration_report_t{.achieved_error = 1,
            .max_error = 1,
            .refinement_limited = true,
            .limited_gain_error = integration_error_t{.error = 0.5, .coordinate = 3}}};

        auto sample_traces(std::span<scalar_t const> coordinates) const -> sampling_result_t override
        {
            return std::vector<sample_t>(
                coordinates.size(), {.gain = 1, .differential_sensitivity = 2, .transfer_elasticity = std::nullopt});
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

    test_app_t const& test_app = test_app_t::instance();
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    model::device_t device;
    model::curves_t curves;
    property_model_t::undo_stack_t undo_stack;
    command::qt::stack_adapter_t undo_stack_adapter{undo_stack};
    property_model_t device_model{undo_stack, hierarchical_inspector_factory_t{}};
    qt::curve_preview_model_t preview_model;

    // stands in for the live session, which needs a driver
    QQmlPropertyMap session_view;
    QQmlPropertyMap palette;

    QQmlEngine engine;
    QSignalSpy qml_warnings{&engine, &QQmlEngine::warnings};
    QQuickWindow window;
    std::unique_ptr<QQuickItem> view;
    GraphWidget* graph = nullptr;
    QQuickItem* status_view = nullptr;
    QQuickItem* status_text = nullptr;
    QObject* status_menu = nullptr;

    auto SetUp() -> void override
    {
        undo_stack.observer(&undo_stack_adapter);
        device.dpi.value(800);
        device_model.load_config(device);
        session_view.insert("statusMarkup", QString{});
        palette.insert("window", QColor{Qt::black});
        palette.insert("mid", QColor{Qt::gray});

        auto& context = *engine.rootContext();
        context.setContextProperty("qtVersion", QT_VERSION);
        context.setContextProperty("deviceModel", &device_model);
        context.setContextProperty("curvePreviewModel", &preview_model);
        context.setContextProperty("sessionView", &session_view);
        context.setContextProperty("sysPalette", &palette);

        auto component = QQmlComponent{&engine};
        component.loadFromModule("Curves", "GraphView");
        view.reset(qobject_cast<QQuickItem*>(component.create()));
        ASSERT_TRUE(view) << component.errorString().toStdString();

        window.resize(800, 600);
        view->setParentItem(window.contentItem());
        view->setSize({800, 600});

        graph = view->findChild<GraphWidget*>();
        status_view = view->findChild<QQuickItem*>("statusView");
        status_text = view->findChild<QQuickItem*>("statusText");
        status_menu = view->findChild<QObject*>("statusMenu");
        ASSERT_TRUE(graph && status_view && status_text && status_menu);
    }

    // a binding loop, for example, is only a warning
    auto TearDown() -> void override { EXPECT_EQ(qml_warnings.count(), 0) << first_warning(); }

    auto first_warning() const -> std::string
    {
        if (qml_warnings.isEmpty()) return {};
        return qml_warnings.front().front().value<QList<QQmlError>>().front().toString().toStdString();
    }

    auto report(source_t source, QString const& text, severity_t severity) -> void
    {
        session_view.insert("statusMarkup", qt::status_message_markup(source, {.text = text, .severity = severity}));
        settle();
    }

    auto publish_failure(QString const& text) -> void
    {
        preview_model.publish({qt::curve_preview_failure_t{text}});
        settle();
    }

    // publishes a target that can be sampled, but whose integration missed its tolerance
    auto publish_limited_target() -> void
    {
        preview_model.publish({qt::previewed_target_t{std::make_shared<limited_target_t>()}});
        settle();
    }

    auto publish_target() -> void
    {
        preview_model.publish(qt::create_curve_preview(curves));
        settle();
    }

    // applies deferred layout
    auto settle() -> void { QCoreApplication::processEvents(); }

    auto text() const -> QString
    {
        auto result = QString{};
        QMetaObject::invokeMethod(
            status_text, "getText", qReturnArg(result), 0, status_text->property("length").toInt());
        return result.replace(QChar::ParagraphSeparator, '\n').replace(QChar::LineSeparator, '\n');
    }

    // whether the vertical scroll bar is there; attached properties are not reachable by name from here
    auto has_scroll_bar() const -> bool
    {
        return std::ranges::any_of(status_view->findChildren<QQuickItem*>(), [](QQuickItem const* item) {
            return item->inherits("QQuickScrollBar") && item->property("orientation").toInt() == Qt::Vertical
                && item->property("visible").toBool();
        });
    }

    auto selected_text() const -> QString { return status_text->property("selectedText").toString(); }

    auto status_center() const -> QPoint
    {
        return status_view->mapToScene({status_view->width() / 2, status_view->height() / 2}).toPoint();
    }

    auto drag(QPoint const& from, QPoint const& to) -> void
    {
        QTest::mousePress(&window, Qt::LeftButton, {}, from);
        for (auto step = 1; step <= 10; ++step) QTest::mouseMove(&window, from + (to - from) * step / 10);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, to);
    }

    auto wheel(QPoint const& position) -> void { QTest::wheelEvent(&window, position, {0, 120}); }

    static auto long_text() -> QString
    {
        auto lines = QStringList{};
        for (auto line = 0; line < 100; ++line) lines.append(QStringLiteral("line %1").arg(line));
        return lines.join('\n');
    }

    QPoint const outside{200, 500};
};

//
// publication
//

TEST_F(graph_view_integration_test_t, is_hidden_without_messages)
{
    publish_target();
    EXPECT_FALSE(status_view->property("visible").toBool());
}

TEST_F(graph_view_integration_test_t, shows_session_and_preview_messages_together)
{
    report(source_t::last_action, "disk full", severity_t::error);
    publish_failure("bad curve");

    EXPECT_EQ(text(), "Error (last action)\ndisk full\nError (current preview)\nCurve preview unavailable: bad curve");
}

TEST_F(graph_view_integration_test_t, successful_preview_withdraws_only_its_own_failure)
{
    report(source_t::last_action, "disk full", severity_t::error);
    publish_failure("bad curve");
    publish_target();

    EXPECT_EQ(text(), "Error (last action)\ndisk full");
}

TEST_F(graph_view_integration_test_t, session_update_keeps_preview_failure)
{
    report(source_t::last_action, "disk full", severity_t::error);
    publish_failure("bad curve");
    session_view.insert("statusMarkup", QString{});
    settle();

    EXPECT_EQ(text(), "Error (current preview)\nCurve preview unavailable: bad curve");
}

TEST_F(graph_view_integration_test_t, tells_preview_warning_from_applied_curve_warning)
{
    report(source_t::applied_curve, "applied", severity_t::warning);
    publish_limited_target();

    EXPECT_THAT(text().toStdString(),
        AllOf(StartsWith("Warning (last applied curve)\napplied\nWarning (current preview)\n"),
            HasSubstr("could not be integrated accurately enough")));
}

TEST_F(graph_view_integration_test_t, requests_missing_dpi)
{
    device_model.set_value("dpi", 0, false);
    settle();

    EXPECT_EQ(text(), "Enter mouse DPI to continue.");
}

//
// layout
//

TEST_F(graph_view_integration_test_t, short_message_is_no_larger_than_its_text)
{
    report(source_t::last_action, "note", severity_t::info);

    EXPECT_LT(status_view->width(), graph->status_area().width() / 2);
}

TEST_F(graph_view_integration_test_t, long_line_wraps_inside_graph)
{
    report(source_t::last_action, QString{"word "}.repeated(200), severity_t::info);

    EXPECT_LE(status_text->width(), graph->status_area().width());
}

TEST_F(graph_view_integration_test_t, long_message_leaves_half_of_graph_uncovered)
{
    report(source_t::last_action, long_text(), severity_t::error);

    EXPECT_LE(status_view->height(), graph->height() / 2);
}

TEST_F(graph_view_integration_test_t, long_message_scrolls_to_its_end)
{
    report(source_t::last_action, long_text(), severity_t::error);

    auto* const flickable = status_view->property("contentItem").value<QQuickItem*>();
    EXPECT_GE(flickable->property("contentHeight").toReal(), status_text->property("contentHeight").toReal());
}

TEST_F(graph_view_integration_test_t, scroll_bar_shows_that_a_long_message_continues)
{
    report(source_t::last_action, long_text(), severity_t::error);

    EXPECT_TRUE(has_scroll_bar());
}

TEST_F(graph_view_integration_test_t, short_message_has_no_scroll_bar)
{
    report(source_t::last_action, "note", severity_t::info);

    EXPECT_FALSE(has_scroll_bar());
}

//
// selection
//

TEST_F(graph_view_integration_test_t, message_is_read_only)
{
    EXPECT_TRUE(status_text->property("readOnly").toBool());
}

TEST_F(graph_view_integration_test_t, dragging_across_message_selects_part_of_it)
{
    report(source_t::last_action, "one two three four five six seven", severity_t::info);
    auto const center = status_center();
    drag(center - QPoint{40, 0}, center + QPoint{40, 0});

    EXPECT_TRUE(!selected_text().isEmpty() && text().contains(selected_text()));
}

TEST_F(graph_view_integration_test_t, right_click_opens_menu)
{
    report(source_t::last_action, "one two three four five six seven", severity_t::info);
    QTest::mouseClick(&window, Qt::RightButton, {}, status_center());

    EXPECT_TRUE(QTest::qWaitFor([&] { return status_menu->property("visible").toBool(); }, 1000));
}

TEST_F(graph_view_integration_test_t, panning_keeps_selection)
{
    publish_failure("bad curve");
    QMetaObject::invokeMethod(status_text, "selectAll");
    graph->pan({-50.0, 0.0});
    settle();

    EXPECT_FALSE(selected_text().isEmpty());
}

//
// graph interaction
//

struct graph_view_interaction_test_t : graph_view_integration_test_t
{
    QRectF domain;

    auto SetUp() -> void override
    {
        graph_view_integration_test_t::SetUp();
        ASSERT_FALSE(HasFatalFailure());
        publish_target();
        report(source_t::applied_curve, long_text(), severity_t::warning);
        domain = graph->domain();
    }
};

TEST_F(graph_view_interaction_test_t, dragging_outside_message_pans)
{
    drag(outside, outside + QPoint{100, -50});
    EXPECT_NE(graph->domain(), domain);
}

TEST_F(graph_view_interaction_test_t, dragging_inside_message_does_not_pan)
{
    drag(status_center(), status_center() + QPoint{20, 40});
    EXPECT_EQ(graph->domain(), domain);
}

TEST_F(graph_view_interaction_test_t, wheel_outside_message_zooms)
{
    wheel(outside);
    EXPECT_NE(graph->domain(), domain);
}

TEST_F(graph_view_interaction_test_t, wheel_inside_short_message_does_not_zoom)
{
    report(source_t::last_action, "note", severity_t::info);
    wheel(status_center());
    EXPECT_EQ(graph->domain(), domain);
}

TEST_F(graph_view_interaction_test_t, preview_with_warning_pans)
{
    publish_limited_target();
    drag(outside, outside + QPoint{100, -50});
    EXPECT_NE(graph->domain(), domain);
}

TEST_F(graph_view_interaction_test_t, wheel_inside_message_does_not_zoom)
{
    wheel(status_center());
    EXPECT_EQ(graph->domain(), domain);
}

} // namespace
} // namespace crv
