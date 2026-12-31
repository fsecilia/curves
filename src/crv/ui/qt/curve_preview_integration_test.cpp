// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises the preview from its model, through a qml binding, to the graph
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/i18n.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/test/test.hpp>
#include <crv/tuple.hpp>
#include <crv/ui/qt/curve_preview_construction.hpp>
#include <crv/ui/qt/curve_preview_model.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <crv/ui/qt/widgets/graph.hpp>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <cstddef>
#include <memory>
#include <tuple>

namespace crv::qt {
namespace {

struct curve_preview_integration_test_t : Test
{
    using retained_target_composition_t = pipeline::configuration::retained_target_composition_t;

    test_app_t const& test_app = test_app_t::instance();
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    previewed_target_t const target{retained_target_composition_t::create_builder()(model::curves_t{}).value()};
    curve_preview_failure_t const failure{"failure"};

    curve_preview_model_t model;
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    GraphWidget* graph = nullptr;

    auto SetUp() -> void override
    {
        static_cast<void>(qmlRegisterType<GraphWidget>("CurvesTest", 1, 0, "GraphWidget"));
        engine.rootContext()->setContextProperty("curvePreviewModel", &model);

        auto component = QQmlComponent{&engine};
        component.setData("import CurvesTest\n"
                          "GraphWidget {\n"
                          "    preview: curvePreviewModel.preview\n"
                          "    function clearPreview() { preview = undefined }\n"
                          "    function replacePreview() { preview = 'curve' }\n"
                          "}\n",
            {});
        root.reset(component.create());
        graph = qobject_cast<GraphWidget*>(root.get());
        ASSERT_NE(graph, nullptr) << component.errorString().toStdString();
    }

    auto preview() const -> curve_preview_t { return unpack_curve_preview(graph->preview()); }

    auto expect_absent() const -> void { EXPECT_TRUE(std::holds_alternative<std::monostate>(preview().state)); }

    // the graph shares the published target, so nothing was built or copied on the way
    auto expect_target() const -> void { EXPECT_EQ(preview().target(), &*target); }

    auto expect_failure(QString const& message) const -> void
    {
        auto const actual = preview();
        ASSERT_NE(actual.failure(), nullptr);
        EXPECT_EQ(actual.failure()->message, message);
    }
};

TEST_F(curve_preview_integration_test_t, graph_starts_without_preview)
{
    expect_absent();
}

TEST_F(curve_preview_integration_test_t, graph_receives_target)
{
    model.publish({target});
    expect_target();
}

TEST_F(curve_preview_integration_test_t, failure_replaces_target)
{
    model.publish({target});
    model.publish({failure});
    expect_failure("failure");
}

TEST_F(curve_preview_integration_test_t, target_replaces_failure)
{
    model.publish({failure});
    model.publish({target});
    expect_target();
}

TEST_F(curve_preview_integration_test_t, absent_preview_replaces_target)
{
    model.publish({target});
    model.publish({});
    expect_absent();
}

TEST_F(curve_preview_integration_test_t, undefined_replaces_target_with_absent_preview)
{
    model.publish({target});
    ASSERT_TRUE(QMetaObject::invokeMethod(graph, "clearPreview"));
    expect_absent();
}

TEST_F(curve_preview_integration_test_t, unexpected_value_replaces_target_with_failure)
{
    model.publish({target});
    ASSERT_TRUE(QMetaObject::invokeMethod(graph, "replacePreview"));
    expect_failure("The preview received a value of unexpected type QString.");
}

//
// registered curves
//

struct curve_preview_registered_curve_integration_test_t
    : curve_preview_integration_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t>>
{};

TEST_P(curve_preview_registered_curve_integration_test_t, graph_shares_constructed_target)
{
    auto const [id, interpretation] = GetParam();
    auto curves = model::curves_t{};
    curves.active.value(id);
    tuple::visit_at(curves.configs, static_cast<std::size_t>(id),
        [&](auto& config) { config.interpretation.value(interpretation); });
    auto const constructed = create_curve_preview(curves);
    ASSERT_NE(constructed.target(), nullptr);

    model.publish(constructed);

    EXPECT_EQ(preview().target(), constructed.target());
}

INSTANTIATE_TEST_SUITE_P(curves, curve_preview_registered_curve_integration_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update curve_preview_registered_curve_integration_test_t");

} // namespace
} // namespace crv::qt
