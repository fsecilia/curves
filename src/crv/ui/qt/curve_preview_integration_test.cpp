// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises the preview from its model, through a qml binding, to the graph
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/i18n.hpp>
#include <crv/model/curves/curves.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/curve_preview_model.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <crv/ui/qt/widgets/graph.hpp>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <memory>

namespace crv::qt {
namespace {

struct curve_preview_integration_test_t : Test
{
    using scalar_t = float_t;

    test_app_t const& test_app = test_app_t::instance();
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    composed_curve_t const curve
        = model::curves::create_composed_curve<scalar_t>(model::curves::synchronous_config_t{}).value();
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

    auto expect_curve() const -> void
    {
        auto const actual = preview();
        ASSERT_NE(actual.curve(), nullptr);
        EXPECT_EQ((*actual.curve())(scalar_t{7}), curve(scalar_t{7}));
    }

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

TEST_F(curve_preview_integration_test_t, graph_receives_curve)
{
    model.publish({curve});
    expect_curve();
}

TEST_F(curve_preview_integration_test_t, failure_replaces_curve)
{
    model.publish({curve});
    model.publish({failure});
    expect_failure("failure");
}

TEST_F(curve_preview_integration_test_t, curve_replaces_failure)
{
    model.publish({failure});
    model.publish({curve});
    expect_curve();
}

TEST_F(curve_preview_integration_test_t, absent_preview_replaces_curve)
{
    model.publish({curve});
    model.publish({});
    expect_absent();
}

TEST_F(curve_preview_integration_test_t, undefined_replaces_curve_with_absent_preview)
{
    model.publish({curve});
    ASSERT_TRUE(QMetaObject::invokeMethod(graph, "clearPreview"));
    expect_absent();
}

TEST_F(curve_preview_integration_test_t, unexpected_value_replaces_curve_with_failure)
{
    model.publish({curve});
    ASSERT_TRUE(QMetaObject::invokeMethod(graph, "replacePreview"));
    expect_failure("The preview received a value of unexpected type QString.");
}

} // namespace
} // namespace crv::qt
