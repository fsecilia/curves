// SPDX-License-Identifier: MIT

/// \file
/// \brief builds and keeps targets with the production stages, without a compiler
///
/// A target is only useful to a preview if it is the one that the compiler would fit. These tests keep each target
/// after everything that built it is gone, and then fit a spline to it as the compiler does. Any difference in the
/// target, its critical points, or its policy would change the packed result.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "target_composition.hpp"
#include <crv/curves/curve_interpretation.hpp>
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/curves.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/shaping/domain_warp_curve.hpp>
#include <crv/shaping/onset_fade_curve.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/shaping/transforms/onset_fade.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/construction/spline_partition.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/nast.hpp>
#include <crv/transitions/smoothstep.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <functional>
#include <gmock/gmock.h>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration {
namespace {

struct target_composition_integration_test_t : Test
{
    using sut_t = target_composition_t;
    using target_policy_t = sut_t::policy_t;
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = sut_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using jet_t = crv::jet_t<scalar_t>;
    using interpretation_t = curves::curve_interpretation_t;
    using gain_t = pipeline_t::gain_t;
    using spline_factory_t
        = spline::spline_factory_t<spline_policy_t, spline::spline_generator_factory_t<spline_policy_t>>;
    using integration_report_t = model::construction::integration_report_t<scalar_t>;

    // Hides the type of a target that outlives its construction. The spline is fitted only when asked for.
    struct retained_t
    {
        std::function<scalar_t(scalar_t)> gain;
        std::function<jet_t(jet_t)> transfer;
        std::function<spline_factory_t::result_t(gain_t&)> fit;
        scalar_t domain_end;
        std::vector<scalar_t> critical_points;
        std::optional<integration_report_t> integration;
    };

    struct retainer_t
    {
        template <typename interpreted_target_t> auto operator()(interpreted_target_t interpreted) const -> retained_t
        {
            auto const kept = std::make_shared<interpreted_target_t const>(std::move(interpreted));
            return {
                .gain = [kept](scalar_t x) { return kept->target.gain(x); },
                .transfer = [kept](jet_t x) { return kept->target.transfer(x); },
                .fit =
                    [kept](gain_t& gain) {
                        return spline_factory_t{.create_generator = {}}(gain, kept->target,
                            spline_policy_t::spline_gain_tolerance,
                            spline::create_spline_partition<x_t>(kept->critical_points, kept->domain_end));
                    },
                .domain_end = kept->domain_end,
                .critical_points = kept->critical_points,
                .integration = kept->integration,
            };
        }
    };

    // builds a target, then discards the builder and the config
    template <typename builder_t>
    static auto retain(builder_t const& builder, model::curves_t const& curves)
        -> std::expected<retained_t, typename builder_t::error_t>
    {
        using result_t = std::expected<retained_t, typename builder_t::error_t>;
        return builder(
            curves, sut_t::domain_end,
            [](auto interpreted) -> result_t { return retainer_t{}(std::move(interpreted)); },
            [](auto error) -> result_t { return std::unexpected{typename builder_t::error_t{std::move(error)}}; });
    }

    static auto visit_active(model::curves_t& curves, auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    static auto quality(retained_t const& retained, spline_policy_t::refinement_report_t const& report)
        -> compiler_t::quality_report_t
    {
        return {.spline = report,
            .integration_error = retained.integration ? retained.integration->limited_gain_error : std::nullopt};
    }
};

// --------------------------------------------------------------------------------------------------------------------
// registered curves
// --------------------------------------------------------------------------------------------------------------------

struct target_composition_registered_curve_test_t
    : target_composition_integration_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t>>
{
    interpretation_t const interpretation = std::get<1>(GetParam());

    auto author() const -> model::profile_t
    {
        auto profile = model::profile_t{};
        profile.curves.active.value(std::get<0>(GetParam()));
        visit_active(profile.curves, [&](auto& config) { config.interpretation.value(interpretation); });
        return profile;
    }

    retained_t const retained = retain(sut_t::create_builder(), author().curves).value();
};

TEST_P(target_composition_registered_curve_test_t, retained_target_fits_same_spline_as_compiler)
{
    auto device = model::device_t{};
    device.dpi.value(800);
    auto const compiled = compiler_t{}(device, author());
    ASSERT_TRUE(compiled);

    auto gain = gain_t{};
    auto const report = retained.fit(gain);

    ASSERT_TRUE(report);
    EXPECT_EQ(gain, compiled->runtime.gain);
    EXPECT_EQ(quality(retained, *report), compiled->quality);
}

TEST_P(target_composition_registered_curve_test_t, covers_runtime_domain)
{
    EXPECT_EQ(retained.domain_end, from_fixed<scalar_t>(spline_policy_t::domain_end_fixed));
}

TEST_P(target_composition_registered_curve_test_t, reports_integration_only_for_a_sensitivity)
{
    EXPECT_EQ(retained.integration.has_value(), interpretation == interpretation_t::sensitivity);
}

INSTANTIATE_TEST_SUITE_P(curves, target_composition_registered_curve_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update target_composition_registered_curve_test_t");

TEST_F(target_composition_integration_test_t, reports_critical_point_of_curve)
{
    auto const curves = model::curves_t{};
    auto const sync_speed = std::get<0>(curves.configs).specific.sync_speed.value();

    auto const retained = retain(sut_t::create_builder(), curves);

    ASSERT_TRUE(retained);
    EXPECT_THAT(retained->critical_points, Contains(sync_speed));
}

TEST_F(target_composition_integration_test_t, sensitivity_still_rejects_coordinates_that_were_not_assessed)
{
    auto curves = model::curves_t{};
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    auto const coordinate = target_policy_t::sensitivity_first_query / 2;

    auto const retained = retain(sut_t::create_builder(), curves);

    ASSERT_TRUE(retained);
    EXPECT_THAT([&] { static_cast<void>(retained->gain(coordinate)); },
        (throws_diagnostic<spline::curve_target_error_t<scalar_t>>(spline::curve_target_error_t<scalar_t>{
            .reason = spline::curve_target_error_reason_t::coordinate_before_first_query,
            .operation = spline::curve_target_operation_t::gain,
            .coordinate = coordinate})));
}

TEST_F(target_composition_integration_test_t, rejected_config_keeps_its_error)
{
    auto curves = model::curves_t{};
    std::get<0>(curves.configs).common.offset.begin.value(1.0);

    auto const retained = retain(sut_t::create_builder(), curves);

    ASSERT_FALSE(retained);
    EXPECT_EQ(
        retained.error(), sut_t::builder_t::error_t{model::construction::curve_admission_error_t::unsupported_shaping});
}

// This curve is well defined, but its gain is too large for the runtime format. It can be drawn and not applied.
struct target_composition_unrepresentable_gain_test_t : target_composition_integration_test_t,
                                                        WithParamInterface<curves::curve_interpretation_t>
{
    model::profile_t profile;

    target_composition_unrepresentable_gain_test_t()
    {
        profile.curves.active.value(model::curve_id_t::log_normal);
        auto& config = std::get<1>(profile.curves.configs);
        config.interpretation.value(GetParam());
        config.common.scale.output.value(2.0);
        config.specific.baseline.value(0.0);
        config.specific.limit.value(1000.0);
        config.specific.max_accel.value(1000.0);
    }
};

TEST_P(target_composition_unrepresentable_gain_test_t, target_is_built)
{
    auto const retained = retain(sut_t::create_builder(), profile.curves);

    ASSERT_TRUE(retained);
    EXPECT_GT(retained->gain(sut_t::domain_end), spline_policy_t::y_limit);
}

TEST_P(target_composition_unrepresentable_gain_test_t, only_the_spline_is_refused)
{
    using spline_error_t = spline::spline_construction_error_t<x_t>;
    auto device = model::device_t{};
    device.dpi.value(800);

    auto const compiled = compiler_t{}(device, profile);

    ASSERT_FALSE(compiled);
    auto const& error = std::get<1>(compiled.error());
    ASSERT_TRUE(std::holds_alternative<spline_error_t>(error.detail));
    EXPECT_EQ(std::get<spline_error_t>(error.detail).reason,
        spline::spline_construction_error_reason_t::gain_anchor_not_representable);
}

INSTANTIATE_TEST_SUITE_P(interpretations, target_composition_unrepresentable_gain_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// --------------------------------------------------------------------------------------------------------------------
// injected curves
//
// No config can describe these yet. Only the curve factory is replaced, so every other stage and its policy is the one
// that the composition root chose.
// --------------------------------------------------------------------------------------------------------------------

struct target_composition_injected_curve_fixture_t : target_composition_integration_test_t
{
    template <typename curve_t> struct injected_curve_factory_t
    {
        using error_t = model::authored_curve_error_t;

        curve_t curve;

        auto operator()(auto const&) const -> std::expected<curve_t, error_t> { return curve; }
    };

    struct built_t
    {
        retained_t retained;
        gain_t gain{};
        compiler_t::quality_report_t quality;
        std::function<scalar_t(scalar_t)> authored;
    };

    // keeps the target of a curve, and compiles the same curve with the same builder
    template <typename curve_t> static auto build(curve_t curve, interpretation_t interpretation) -> built_t
    {
        using production_t = sut_t::builder_t;
        using curve_builder_t
            = model::construction::authored_curve_builder_t<scalar_t, production_t::curve_builder_t::curve_admitter_t,
                injected_curve_factory_t<curve_t>, production_t::curve_builder_t::output_builder_t>;
        using builder_t = model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t,
            production_t::critical_point_builder_t, production_t::gain_target_builder_t,
            production_t::sensitivity_target_builder_t>;
        using gain_compiler_t = construction::gain_compiler_t<spline_policy_t, builder_t, spline_factory_t>;

        auto const production = sut_t::create_builder();
        auto const builder = builder_t{
            .build_curve = {
                .admit_curves = production.build_curve.admit_curves,
                .create_curve = {curve},
                .shape_curve = production.build_curve.shape_curve,
            },
            .build_critical_points = production.build_critical_points,
            .build_gain_target = production.build_gain_target,
            .build_sensitivity_target = production.build_sensitivity_target,
        };
        auto const compile = gain_compiler_t{.build_target = builder, .build_spline = {.create_generator = {}}};

        auto curves = model::curves_t{};
        std::get<0>(curves.configs).interpretation.value(interpretation);
        auto gain = gain_t{};
        auto const quality = compile(gain, curves);
        return {
            .retained = retain(builder, curves).value(),
            .gain = gain,
            .quality = quality.value(),
            .authored = curve,
        };
    }

    static auto power_law(scalar_t power) -> curves::power_law_t<scalar_t>
    {
        return curves::power_law_t<scalar_t>::construct({.unit_speed = 10, .power = power}).value();
    }

    static auto synchronous(scalar_t sync_speed, scalar_t smooth) -> curves::synchronous_t<scalar_t>
    {
        auto config = curves::synchronous_config_t{};
        config.sync_speed.value(sync_speed);
        config.smooth.value(smooth);
        return curves::synchronous_t<scalar_t>::construct(curves::to_params<scalar_t>(config)).value();
    }

    // composes the agreed shape of a production offset
    template <typename transition_t, typename curve_t>
    static auto faded_offset(curve_t curve, scalar_t begin, scalar_t width)
    {
        using warp_t = shaping::transforms::domain_warp_t<scalar_t, transition_t>;
        using fade_t = shaping::transforms::onset_fade_t<scalar_t>;
        using warped_t = shaping::domain_warp_curve_t<warp_t, curve_t>;
        return shaping::onset_fade_curve_t<fade_t, warped_t>{fade_t::construct(begin, sut_t::domain_end).value(),
            warped_t{warp_t::construct(begin, width, {}).value(), std::move(curve)}};
    }
};

struct injected_curve_case_t
{
    using fixture_t = target_composition_injected_curve_fixture_t;

    char const* name;
    fixture_t::built_t (*build)(curves::curve_interpretation_t);
};

struct target_composition_injected_curve_test_t
    : target_composition_injected_curve_fixture_t,
      WithParamInterface<std::tuple<injected_curve_case_t, curves::curve_interpretation_t>>
{
    interpretation_t const interpretation = std::get<1>(GetParam());
    built_t const built = std::get<0>(GetParam()).build(interpretation);
};

TEST_P(target_composition_injected_curve_test_t, retained_target_fits_same_spline_as_compiler)
{
    auto gain = gain_t{};
    auto const report = built.retained.fit(gain);

    ASSERT_TRUE(report);
    EXPECT_EQ(gain, built.gain);
    EXPECT_EQ(quality(built.retained, *report), built.quality);
}

// a gain is the authored function, and a sensitivity has it as the slope of its transfer
TEST_P(target_composition_injected_curve_test_t, follows_authored_function)
{
    static constexpr auto inputs = std::array<scalar_t, 9>{
        target_policy_t::sensitivity_first_query, 1e-9, 0.1, 1, 16, 17, 40, 255, sut_t::domain_end};

    auto expected = std::array<scalar_t, inputs.size()>{};
    auto actual = expected;
    for (auto index = std::size_t{}; index < inputs.size(); ++index)
    {
        auto const x = inputs[index];
        expected[index] = built.authored(x);
        actual[index] = interpretation == interpretation_t::gain ? built.retained.gain(x)
                                                                 : tangent(built.retained.transfer(jet_t{x, 1}));
    }
    EXPECT_EQ(actual, expected);
}

// the authored slope at the origin may be infinite, but the slope of the transfer is the authored value there
TEST_P(target_composition_injected_curve_test_t, transfer_is_regular_at_origin)
{
    EXPECT_EQ(built.retained.transfer(jet_t{0, 1}), (jet_t{0, built.authored(0)}));
}

auto injected_curve_cases() -> std::vector<injected_curve_case_t>
{
    using fixture_t = target_composition_injected_curve_fixture_t;
    using power_law_t = curves::power_law_t<fixture_t::scalar_t>;
    using expm1_t = curves::expm1_t<fixture_t::scalar_t>;
    using reversed_hyperbola_t = curves::reversed_hyperbola_t<fixture_t::scalar_t>;
    using c1_t = transitions::smoothstep_t;
    using cinfinity_t = transitions::nast_t;

    return {
        {"power_law_tenth", [](auto how) { return fixture_t::build(fixture_t::power_law(0.1), how); }},
        {"power_law_hundredth", [](auto how) { return fixture_t::build(fixture_t::power_law(0.01), how); }},
        {"power_law_cubic",
            [](auto how) {
                return fixture_t::build(power_law_t::construct({.unit_speed = 100, .power = 3}).value(), how);
            }},
        {"expm1", [](auto how) { return fixture_t::build(expm1_t::construct({.speed_scale = 100}).value(), how); }},
        {"reversed_hyperbola",
            [](auto how) {
                return fixture_t::build(
                    reversed_hyperbola_t::construct({.pole_speed = 512, .numerator = 512}).value(), how);
            }},
        {"faded_hard_offset_tenth",
            [](auto how) {
                return fixture_t::build(fixture_t::faded_offset<c1_t>(fixture_t::power_law(0.1), 16, 0), how);
            }},
        {"faded_offset_tenth_without_hold",
            [](auto how) {
                return fixture_t::build(fixture_t::faded_offset<c1_t>(fixture_t::power_law(0.1), 0, 1), how);
            }},
        {"faded_nast_offset_tenth",
            [](auto how) {
                return fixture_t::build(fixture_t::faded_offset<cinfinity_t>(fixture_t::power_law(0.1), 16, 1), how);
            }},
        {"faded_offset_synchronous_cusp",
            [](auto how) {
                return fixture_t::build(fixture_t::faded_offset<c1_t>(fixture_t::synchronous(5, 1), 2, 1), how);
            }},
    };
}
INSTANTIATE_TEST_SUITE_P(curves, target_composition_injected_curve_test_t,
    Combine(ValuesIn(injected_curve_cases()),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));

// A small power is steepest at the origin, where quadrature needs the most depth. Its mean is known exactly.
struct target_composition_fractional_origin_test_t : target_composition_injected_curve_fixture_t,
                                                     WithParamInterface<float_t>
{};

TEST_P(target_composition_fractional_origin_test_t, integrates_sensitivity_within_policy_tolerance)
{
    auto const power = GetParam();
    auto const built = build(power_law(power), interpretation_t::sensitivity);

    auto max_error = scalar_t{};
    for (auto const x : {target_policy_t::sensitivity_first_query, 1e-12, 1e-6, 1e-3, 1.0, 100.0, sut_t::domain_end})
    {
        auto const expected = std::pow(x / 10, power) / (power + 1);
        max_error = std::max(max_error, std::abs(built.retained.gain(x) - expected));
    }
    EXPECT_LE(max_error, target_policy_t::sensitivity_gain_tolerance);
}

INSTANTIATE_TEST_SUITE_P(powers, target_composition_fractional_origin_test_t, Values(0.01, 0.1, 0.25, 0.5));

} // namespace
} // namespace crv::pipeline::configuration
