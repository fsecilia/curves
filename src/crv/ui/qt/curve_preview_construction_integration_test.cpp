// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises the preview from loaded and edited configurations to the published model
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_construction.hpp"
#include <crv/i18n.hpp>
#include <crv/serialization/toml/toml.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/command/stack_adapter.hpp>
#include <crv/ui/qt/curve_preview_model.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <crv/ui/qt/property_model.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <sstream>

namespace crv::qt {
namespace {

using curve_id_t = model::curves::curve_id_t;

struct curve_preview_construction_test_t : Test
{
    using scalar_t = float_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    model::curves_t curves;
};

//
// valid configurations
//

struct curve_preview_construction_valid_test_t : curve_preview_construction_test_t, WithParamInterface<curve_id_t>
{};

TEST_P(curve_preview_construction_valid_test_t, holds_alternative_of_active_curve)
{
    curves.active.value(GetParam());

    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.curve(), nullptr);
    EXPECT_EQ(preview.curve()->variant.index(), static_cast<std::size_t>(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(curves, curve_preview_construction_valid_test_t,
    Values(curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp));

TEST_F(curve_preview_construction_test_t, reads_config_of_active_curve)
{
    std::get<0>(curves.configs).specific.motivity.value(4.0);
    EXPECT_EQ((*create_curve_preview(curves).curve())(scalar_t{0}), 0.25);
}

TEST_F(curve_preview_construction_test_t, ignores_invalid_config_of_inactive_curve)
{
    std::get<3>(curves.configs).specific.limit.value(0.0);
    EXPECT_NE(create_curve_preview(curves).curve(), nullptr);
}

//
// loaded configurations
//

struct loaded_failure_case_t
{
    char const* name;
    void (*author)(model::curves_t& curves); // selects and configures a curve
    char const* message;
};

struct curve_preview_loaded_failure_test_t : curve_preview_construction_test_t,
                                             WithParamInterface<loaded_failure_case_t>
{
    // saves the authored configuration to a document and loads it into the default one
    curve_preview_loaded_failure_test_t()
    {
        auto authored = model::curves_t{};
        GetParam().author(authored);
        auto document = std::stringstream{};
        serialization::tomlpp::serializer_t{}(authored, document);
        serialization::tomlpp::deserializer_t{}(document, curves);
    }
};

TEST_P(curve_preview_loaded_failure_test_t, reports_reason)
{
    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.failure(), nullptr);
    EXPECT_EQ(preview.failure()->message, QString::fromUtf8(GetParam().message));
}

loaded_failure_case_t const loaded_failure_cases[] = {
    {"log_normal_zero_peak",
        [](model::curves_t& curves) {
            curves.active.value(curve_id_t::log_normal);
            std::get<1>(curves.configs).specific.accel_peak.value(0.0);
        },
        "Curve parameter accel_peak is outside the supported range."},
    {"log_normal_limit_below_baseline",
        [](model::curves_t& curves) {
            curves.active.value(curve_id_t::log_normal);
            std::get<1>(curves.configs).specific.limit.value(0.5);
        },
        "Log-normal limit must be finite and above the baseline."},
    {"smooth_gain_reversed_gains",
        [](model::curves_t& curves) {
            curves.active.value(curve_id_t::smooth_gain);
            std::get<2>(curves.configs).specific.g_f.value(0.5);
        },
        "Smooth gain g_f must be finite and above g_t."},
    {"saturating_ramp_limit_below_baseline",
        [](model::curves_t& curves) {
            curves.active.value(curve_id_t::saturating_ramp);
            std::get<3>(curves.configs).specific.limit.value(0.5);
        },
        "Saturating ramp limit must be finite and above the baseline."},
};
INSTANTIATE_TEST_SUITE_P(documents, curve_preview_loaded_failure_test_t, ValuesIn(loaded_failure_cases),
    test_name_generator_t<loaded_failure_case_t>{});

//
// edited configurations
//

// Connects the inspector's model to the published preview as the application does.
struct curve_preview_edit_test_t : curve_preview_construction_test_t
{
    test_app_t const& test_app = test_app_t::instance();

    property_model_t::undo_stack_t undo_stack;
    command::qt::stack_adapter_t undo_stack_adapter{undo_stack};
    property_model_t properties{undo_stack, hierarchical_inspector_factory_t{}};
    curve_preview_model_t model;

    curve_preview_edit_test_t()
    {
        undo_stack.observer(&undo_stack_adapter);
        QObject::connect(&properties, &property_model_t::valueChanged, &model,
            [this] { model.publish(create_curve_preview(curves)); });
    }

    auto preview() const -> curve_preview_t { return unpack_curve_preview(model.preview()); }
    auto edit(char const* path, scalar_t value) -> void { properties.set_value(path, value, false); }

    auto expect_failure(char const* message) const -> void
    {
        auto const actual = preview();
        ASSERT_NE(actual.failure(), nullptr);
        EXPECT_EQ(actual.failure()->message, QString::fromUtf8(message));
    }
};

struct curve_preview_ramp_edit_test_t : curve_preview_edit_test_t
{
    curve_preview_ramp_edit_test_t()
    {
        curves.active.value(curve_id_t::saturating_ramp);
        properties.load_config(std::get<3>(curves.configs).specific);
        model.publish(create_curve_preview(curves));
    }
};

TEST_F(curve_preview_ramp_edit_test_t, limit_below_baseline_replaces_curve_with_failure)
{
    ASSERT_NE(preview().curve(), nullptr);
    edit("limit", 0.5);
    expect_failure("Saturating ramp limit must be finite and above the baseline.");
}

TEST_F(curve_preview_ramp_edit_test_t, corrected_limit_restores_curve)
{
    edit("limit", 0.5);
    ASSERT_NE(preview().failure(), nullptr);

    edit("limit", 2.0);

    auto const actual = preview();
    ASSERT_NE(actual.curve(), nullptr);
    EXPECT_NEAR((*actual.curve())(scalar_t{1e6}), 2.0, 1e-12);
}

TEST_F(curve_preview_ramp_edit_test_t, undo_restores_curve)
{
    edit("limit", 0.5);
    ASSERT_NE(preview().failure(), nullptr);

    undo_stack.undo();

    EXPECT_NE(preview().curve(), nullptr);
}

struct curve_preview_smooth_gain_edit_test_t : curve_preview_edit_test_t
{
    curve_preview_smooth_gain_edit_test_t()
    {
        curves.active.value(curve_id_t::smooth_gain);
        properties.load_config(std::get<2>(curves.configs).specific);
        model.publish(create_curve_preview(curves));
    }
};

TEST_F(curve_preview_smooth_gain_edit_test_t, reversed_gains_replace_curve_with_failure)
{
    ASSERT_NE(preview().curve(), nullptr);
    edit("g_t", 2.0);
    expect_failure("Smooth gain g_f must be finite and above g_t.");
}

TEST_F(curve_preview_smooth_gain_edit_test_t, corrected_gains_restore_curve)
{
    edit("g_t", 2.0);
    ASSERT_NE(preview().failure(), nullptr);

    edit("g_f", 3.0);

    auto const actual = preview();
    ASSERT_NE(actual.curve(), nullptr);
    EXPECT_EQ((*actual.curve())(scalar_t{0}), 2.0);
}

} // namespace
} // namespace crv::qt
