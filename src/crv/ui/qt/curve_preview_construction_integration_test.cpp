// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises the preview from loaded and edited configurations to the published model
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_construction.hpp"
#include <crv/curves/curve_interpretation.hpp>
#include <crv/i18n.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/serialization/toml/toml.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/continuity.hpp>
#include <crv/ui/qt/command/stack_adapter.hpp>
#include <crv/ui/qt/curve_preview_model.hpp>
#include <crv/ui/qt/packed_curve.hpp>
#include <crv/ui/qt/property_model.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <array>
#include <cstddef>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace crv::qt {
namespace {

using curve_id_t = model::curve_id_t;
using curves::curve_interpretation_t;

struct curve_preview_construction_test_t : Test
{
    using scalar_t = retained_target_t::scalar_t;
    using target_composition_t = pipeline::configuration::target_composition_t;

    // gain and differential sensitivity, at each of a fixed list of coordinates
    using traces_t = std::vector<std::pair<scalar_t, scalar_t>>;
    static constexpr auto domain_end = target_composition_t::domain_end;
    static constexpr auto coordinates = std::array<scalar_t, 6>{0, 1e-3, 1, 5, 17, domain_end};

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    model::curves_t curves;

    static auto visit_active(model::curves_t& curves, auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    static auto sample(curve_preview_t const& preview) -> traces_t
    {
        auto const samples = preview.target()->sample_traces(coordinates).value();
        auto result = traces_t{};
        for (auto const& sample : samples) { result.emplace_back(sample.gain, sample.differential_sensitivity); }
        return result;
    }

    static auto sample_gain(curve_preview_t const& preview, scalar_t coordinate) -> scalar_t
    {
        return preview.target()->sample_traces(std::array{coordinate}).value().front().gain;
    }

    // evaluates a production target that was built without the preview, or its sampler
    auto evaluate_production_target() const -> traces_t
    {
        return target_composition_t::create_builder()(
            curves, domain_end,
            [](auto const& interpreted) -> traces_t {
                auto result = traces_t{};
                for (auto const x : coordinates)
                {
                    auto const transfer = interpreted.target.transfer(jet_t{x, scalar_t{1}});
                    result.emplace_back(interpreted.target.gain(x), tangent(transfer));
                }
                return result;
            },
            [](auto const&) -> traces_t { throw std::runtime_error{"authored curve has no target"}; });
    }

    auto expect_construction_failure(char const* message) const -> void
    {
        auto const preview = create_curve_preview(curves);
        ASSERT_NE(preview.failure(), nullptr);
        EXPECT_EQ(preview.failure()->message, QString::fromUtf8(message));
    }
};

//
// valid configurations
//

struct curve_preview_construction_valid_test_t : curve_preview_construction_test_t,
                                                 WithParamInterface<std::tuple<curve_id_t, curve_interpretation_t>>
{
    curve_interpretation_t const interpretation = std::get<1>(GetParam());

    curve_preview_construction_valid_test_t()
    {
        curves.active.value(std::get<0>(GetParam()));
        visit_active(curves, [&](auto& config) { config.interpretation.value(interpretation); });
    }
};

TEST_P(curve_preview_construction_valid_test_t, agrees_with_production_target)
{
    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.target(), nullptr);
    EXPECT_EQ(sample(preview), evaluate_production_target());
}

TEST_P(curve_preview_construction_valid_test_t, agrees_with_shaped_production_target)
{
    visit_active(curves, [](auto& config) {
        config.common.scale.input.value(2.0);
        config.common.scale.output.value(3.0);
        config.common.anchor.mode.value(model::anchor_mode_t::fixed);
        config.common.anchor.height.value(0.5);
    });
    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.target(), nullptr);
    EXPECT_EQ(sample(preview), evaluate_production_target());
}

TEST_P(curve_preview_construction_valid_test_t, integrates_only_a_sensitivity)
{
    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.target(), nullptr);
    EXPECT_EQ(preview.target()->integration().has_value(), interpretation == curve_interpretation_t::sensitivity);
}

INSTANTIATE_TEST_SUITE_P(curves, curve_preview_construction_valid_test_t,
    Combine(
        Values(curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp),
        Values(curve_interpretation_t::gain, curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update curve_preview_construction_valid_test_t");

TEST_F(curve_preview_construction_test_t, reads_config_of_active_curve)
{
    std::get<0>(curves.configs).specific.motivity.value(4.0);
    EXPECT_EQ(sample_gain(create_curve_preview(curves), 0), 0.25);
}

TEST_F(curve_preview_construction_test_t, ignores_invalid_config_of_inactive_curve)
{
    std::get<3>(curves.configs).specific.limit.value(0.0);
    EXPECT_NE(create_curve_preview(curves).target(), nullptr);
}

// The gain of this curve is too large for the runtime format, so it can be drawn but not applied.
TEST_F(curve_preview_construction_test_t, previews_curve_that_cannot_be_compiled)
{
    curves.active.value(curve_id_t::log_normal);
    auto& config = std::get<1>(curves.configs);
    config.common.scale.output.value(2.0);
    config.specific.baseline.value(0.0);
    config.specific.limit.value(1000.0);
    config.specific.max_accel.value(1000.0);
    auto device = model::device_t{};
    device.dpi.value(800);
    auto profile = model::profile_t{};
    profile.curves = curves;
    ASSERT_FALSE(pipeline::configuration::compiler_t{}(device, profile));

    auto const preview = create_curve_preview(curves);

    ASSERT_NE(preview.target(), nullptr);
    EXPECT_EQ(sample(preview), evaluate_production_target());
}

// continuity only takes effect once an offset has geometry
struct curve_preview_neutral_offset_test_t : curve_preview_construction_test_t,
                                             WithParamInterface<std::tuple<curve_id_t, transitions::continuity_t>>
{
    curve_preview_neutral_offset_test_t() { curves.active.value(std::get<0>(GetParam())); }
};

TEST_P(curve_preview_neutral_offset_test_t, continuity_leaves_preview_unchanged)
{
    auto const expected = create_curve_preview(curves);
    ASSERT_NE(expected.target(), nullptr);

    visit_active(curves, [](auto& config) { config.common.offset.continuity.value(std::get<1>(GetParam())); });
    auto const actual = create_curve_preview(curves);

    ASSERT_NE(actual.target(), nullptr);
    EXPECT_EQ(sample(actual), sample(expected));
}

INSTANTIATE_TEST_SUITE_P(continuities, curve_preview_neutral_offset_test_t,
    Combine(
        Values(curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp),
        Values(transitions::continuity_t::c1, transitions::continuity_t::c3, transitions::continuity_t::cinfinity)));
static_assert(model::curves_count == 4, "update curve_preview_neutral_offset_test_t");

//
// rejected configurations
//

// Applying this config is refused, so drawing the curve without its offset would be misleading.
TEST_F(curve_preview_construction_test_t, reports_dormant_shaping)
{
    std::get<0>(curves.configs).common.offset.begin.value(1.0);
    expect_construction_failure("The selected shaping configuration is not supported.");
}

TEST_F(curve_preview_construction_test_t, reports_invalid_offset_continuity)
{
    std::get<0>(curves.configs).common.offset.continuity.value(static_cast<transitions::continuity_t>(99));
    expect_construction_failure("The selected offset continuity is invalid.");
}

TEST_F(curve_preview_construction_test_t, reports_invalid_curve_selection)
{
    curves.active.value(curve_id_t::count_);
    expect_construction_failure("The selected curve is invalid.");
}

TEST_F(curve_preview_construction_test_t, reports_shaping_that_makes_gain_negative)
{
    auto& anchor = std::get<0>(curves.configs).common.anchor;
    anchor.mode.value(model::anchor_mode_t::offset);
    anchor.height.value(-5.0);
    expect_construction_failure("Output positioning makes authored sensitivity negative.");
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

TEST_F(curve_preview_ramp_edit_test_t, limit_below_baseline_replaces_target_with_failure)
{
    ASSERT_NE(preview().target(), nullptr);
    edit("limit", 0.5);
    expect_failure("Saturating ramp limit must be finite and above the baseline.");
}

TEST_F(curve_preview_ramp_edit_test_t, corrected_limit_restores_target)
{
    edit("limit", 0.5);
    ASSERT_NE(preview().failure(), nullptr);

    edit("limit", 2.0);

    auto const actual = preview();
    ASSERT_NE(actual.target(), nullptr);
    EXPECT_EQ(sample(actual), evaluate_production_target());
}

TEST_F(curve_preview_ramp_edit_test_t, undo_restores_target)
{
    edit("limit", 0.5);
    ASSERT_NE(preview().failure(), nullptr);

    undo_stack.undo();

    EXPECT_NE(preview().target(), nullptr);
}

// scale and anchor are edited through models of their own
struct curve_preview_shaping_edit_test_t : curve_preview_edit_test_t
{
    curve_preview_shaping_edit_test_t()
    {
        properties.load_config(std::get<0>(curves.configs).common.scale);
        model.publish(create_curve_preview(curves));
    }
};

TEST_F(curve_preview_shaping_edit_test_t, output_scale_scales_preview)
{
    auto const before = sample_gain(preview(), 5);
    edit("output", 2.0);
    EXPECT_EQ(sample_gain(preview(), 5), 2.0 * before);
}

TEST_F(curve_preview_shaping_edit_test_t, input_scale_scales_coordinates_of_preview)
{
    static constexpr auto tolerance = 2 * target_composition_t::policy_t::sensitivity_gain_tolerance;
    auto const before = sample_gain(preview(), 5);
    edit("input", 2.0);
    EXPECT_NEAR(sample_gain(preview(), 2.5), before, tolerance);
}

struct curve_preview_offset_edit_test_t : curve_preview_edit_test_t
{
    curve_preview_offset_edit_test_t()
    {
        properties.load_config(std::get<0>(curves.configs).common.offset);
        model.publish(create_curve_preview(curves));
    }
};

TEST_F(curve_preview_offset_edit_test_t, dormant_offset_replaces_target_with_failure)
{
    ASSERT_NE(preview().target(), nullptr);
    edit("begin", 1.0);
    expect_failure("The selected shaping configuration is not supported.");
}

TEST_F(curve_preview_offset_edit_test_t, dormant_width_replaces_target_with_failure)
{
    ASSERT_NE(preview().target(), nullptr);
    edit("width", 1.0);
    expect_failure("The selected shaping configuration is not supported.");
}

TEST_F(curve_preview_offset_edit_test_t, zero_width_restores_target)
{
    edit("width", 1.0);
    ASSERT_NE(preview().failure(), nullptr);

    edit("width", 0.0);

    auto const actual = preview();
    ASSERT_NE(actual.target(), nullptr);
    EXPECT_EQ(sample(actual), evaluate_production_target());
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

TEST_F(curve_preview_smooth_gain_edit_test_t, reversed_gains_replace_target_with_failure)
{
    ASSERT_NE(preview().target(), nullptr);
    edit("g_t", 2.0);
    expect_failure("Smooth gain g_f must be finite and above g_t.");
}

TEST_F(curve_preview_smooth_gain_edit_test_t, corrected_gains_restore_target)
{
    edit("g_t", 2.0);
    ASSERT_NE(preview().failure(), nullptr);

    edit("g_f", 3.0);

    auto const actual = preview();
    ASSERT_NE(actual.target(), nullptr);
    EXPECT_EQ(sample_gain(actual, 0), 2.0);
}

} // namespace
} // namespace crv::qt
