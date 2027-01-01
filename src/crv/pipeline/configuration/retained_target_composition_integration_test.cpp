// SPDX-License-Identifier: MIT

/// \file
/// \brief keeps production targets, and uses them after everything that built them is gone
///
/// A retained target is only useful to a preview if it is the one that the compiler would fit. These tests build with
/// the production stages, discard the config and the builder, and then sample and fit through the interface alone. Any
/// difference in the target, its critical points, or its policy would change the packed spline.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "retained_target_composition.hpp"
#include <crv/curves/curve_interpretation.hpp>
#include <crv/curves/domain.hpp>
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/curves.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/shaping/domain_warp_curve.hpp>
#include <crv/shaping/onset_fade_curve.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/shaping/transforms/onset_fade.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/nast.hpp>
#include <crv/transitions/smoothstep.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <functional>
#include <gmock/gmock.h>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration {
namespace {

struct retained_target_integration_test_t : Test
{
    using sut_t = retained_target_composition_t;
    using target_policy_t = target_composition_t::policy_t;
    using spline_policy_t = sut_t::spline_policy_t;
    using retained_target_t = sut_t::retained_target_t;
    using retained_t = sut_t::builder_t::product_t;
    using scalar_t = sut_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using interpretation_t = curves::curve_interpretation_t;
    using gain_t = retained_target_t::gain_t;
    using sample_t = retained_target_t::sample_t;
    using samples_t = std::vector<sample_t>;
    using coordinates_t = std::vector<scalar_t>;
    using sampling_result_t = retained_target_t::sampling_result_t;
    using sampling_error_t = retained_target_t::sampling_error_t;
    using gain_result_t = retained_target_t::gain_result_t;
    using evaluation_error_t = retained_target_t::evaluation_error_t;
    using curve_error_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    static constexpr auto domain_end = target_composition_t::domain_end;
    static constexpr auto first_query = target_policy_t::sensitivity_first_query;

    // covers the domain out of order, with the origin and the first query in the middle and one coordinate repeated
    static auto scattered_coordinates() -> coordinates_t
    {
        return {17, domain_end, 1e-3, 0, 5, first_query, 100, 0.25, 5};
    }

    static auto visit_active(model::curves_t& curves, auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    static auto author(model::curve_id_t id, interpretation_t interpretation) -> model::profile_t
    {
        auto profile = model::profile_t{};
        profile.curves.active.value(id);
        visit_active(profile.curves, [&](auto& config) { config.interpretation.value(interpretation); });
        return profile;
    }

    // the builder and the config are temporaries, so nothing that they own is left when this returns
    static auto retain(model::curves_t curves) -> retained_t { return sut_t::create_builder()(curves).value(); }

    static auto compile(model::profile_t const& profile) -> compiler_t::result_t
    {
        auto device = model::device_t{};
        device.dpi.value(800);
        return compiler_t{}(device, profile);
    }

    static auto sample_one(retained_target_t const& retained, scalar_t coordinate) -> sample_t
    {
        return retained.sample_traces(coordinates_t{coordinate}).value().front();
    }

    template <typename error_t> static auto evaluation_failure(error_t const& error) -> sampling_result_t
    {
        return std::unexpected{sampling_error_t{.detail = evaluation_error_t{.detail = error}}};
    }
};

// --------------------------------------------------------------------------------------------------------------------
// registered curves
// --------------------------------------------------------------------------------------------------------------------

struct retained_target_registered_curve_test_t
    : retained_target_integration_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t>>
{
    interpretation_t const interpretation = std::get<1>(GetParam());
    model::profile_t const profile = author(std::get<0>(GetParam()), interpretation);
    retained_t const retained = retain(profile.curves);
};

TEST_P(retained_target_registered_curve_test_t, covers_runtime_domain)
{
    EXPECT_EQ(retained->domain_end(), from_fixed<scalar_t>(spline_policy_t::domain_end_fixed));
}

TEST_P(retained_target_registered_curve_test_t, reports_first_query_only_for_a_sensitivity)
{
    EXPECT_EQ(retained->first_query(), interpretation == interpretation_t::sensitivity ? first_query : 0);
}

TEST_P(retained_target_registered_curve_test_t, accepts_the_first_query_that_it_reports)
{
    EXPECT_TRUE(retained->sample_traces(coordinates_t{retained->first_query()}));
}

TEST_P(retained_target_registered_curve_test_t, reports_integration_only_for_a_sensitivity)
{
    EXPECT_EQ(retained->integration().has_value(), interpretation == interpretation_t::sensitivity);
}

TEST_P(retained_target_registered_curve_test_t, fits_same_spline_as_compiler)
{
    auto const compiled = compile(profile);
    ASSERT_TRUE(compiled);

    auto gain = gain_t{};
    auto const quality = retained->compile_gain(gain);

    EXPECT_EQ(gain, compiled->runtime.gain);
    EXPECT_EQ(quality, (gain_result_t{compiled->quality}));
}

TEST_P(retained_target_registered_curve_test_t, fits_same_spline_again_after_sampling)
{
    auto first = gain_t{};
    auto const first_quality = retained->compile_gain(first);
    ASSERT_TRUE(first_quality);
    ASSERT_TRUE(retained->sample_traces(scattered_coordinates()));

    auto second = gain_t{};
    auto const second_quality = retained->compile_gain(second);

    EXPECT_EQ(second, first);
    EXPECT_EQ(second_quality, first_quality);
}

// every sample is the one that its coordinate gives alone, so neither order nor an earlier interval matters
TEST_P(retained_target_registered_curve_test_t, samples_depend_only_on_their_coordinates)
{
    auto const coordinates = scattered_coordinates();
    auto expected = samples_t{};
    for (auto const coordinate : coordinates) expected.push_back(sample_one(*retained, coordinate));

    EXPECT_EQ(retained->sample_traces(coordinates), expected);
}

// every registered default has a positive gain at the origin
TEST_P(retained_target_registered_curve_test_t, traces_meet_their_limits_at_origin)
{
    auto const origin = sample_one(*retained, 0);

    ASSERT_GT(origin.gain, 0);
    EXPECT_EQ(origin,
        (sample_t{.gain = origin.gain, .differential_sensitivity = origin.gain, .transfer_elasticity = scalar_t{1}}));
}

// a gain target would accept this itself, because its curve does
TEST_P(retained_target_registered_curve_test_t, rejects_coordinate_past_end_of_domain)
{
    auto const coordinate = std::nextafter(domain_end, std::numeric_limits<scalar_t>::infinity());
    auto const error = target::trace_coordinate_error_t<scalar_t>{
        .reason = target::trace_coordinate_error_reason_t::outside_domain,
        .coordinate = coordinate,
        .domain_end = domain_end,
    };

    EXPECT_EQ(retained->sample_traces(coordinates_t{1, coordinate}),
        (sampling_result_t{std::unexpected{sampling_error_t{.detail = error}}}));
}

TEST_P(retained_target_registered_curve_test_t, copy_of_handle_outlives_the_original)
{
    auto original = retain(profile.curves);
    auto const expected = original->sample_traces(scattered_coordinates());
    ASSERT_TRUE(expected);
    auto const copy = original;
    original.reset();

    EXPECT_EQ(copy->sample_traces(scattered_coordinates()), expected);
}

INSTANTIATE_TEST_SUITE_P(curves, retained_target_registered_curve_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update retained_target_registered_curve_test_t");

// Scaling the input by s makes the gain at v the unscaled gain at s*v. That holds for a sensitivity too, because the
// mean of f(s*u) up to v is the mean of f(u) up to s*v. The slope of the transfer and its elasticity follow the gain.
struct retained_target_input_scale_test_t
    : retained_target_integration_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t, float_t>>
{
    // leaves room for the integration error of both targets; no default gain is far below 1, so it suits elasticity too
    static constexpr auto tolerance = 8 * target_policy_t::sensitivity_gain_tolerance;

    scalar_t const input_scale = std::get<2>(GetParam());
    model::profile_t const unscaled = author(std::get<0>(GetParam()), std::get<1>(GetParam()));
    model::profile_t const scaled = scale_input(unscaled, input_scale);

    static auto scale_input(model::profile_t profile, scalar_t scale) -> model::profile_t
    {
        visit_active(profile.curves, [&](auto& config) { config.common.scale.input.value(scale); });
        return profile;
    }

    // places coordinates so that they and their scaled counterparts are both inside the domain
    auto physical_coordinates() const -> coordinates_t
    {
        auto const end = domain_end / std::max(input_scale, scalar_t{1});
        return {0, end / 1024, end / 100, end / 7, end / 2, end};
    }
};

TEST_P(retained_target_input_scale_test_t, fits_same_spline_as_compiler)
{
    auto const compiled = compile(scaled);
    ASSERT_TRUE(compiled);

    auto gain = gain_t{};
    auto const quality = retain(scaled.curves)->compile_gain(gain);

    EXPECT_EQ(gain, compiled->runtime.gain);
    EXPECT_EQ(quality, (gain_result_t{compiled->quality}));
}

TEST_P(retained_target_input_scale_test_t, samples_unscaled_traces_at_scaled_coordinates)
{
    auto const physical = physical_coordinates();
    auto curve_coordinates = coordinates_t{};
    std::ranges::transform(
        physical, std::back_inserter(curve_coordinates), [&](scalar_t v) { return input_scale * v; });

    auto const actual = retain(scaled.curves)->sample_traces(physical).value();
    auto const expected = retain(unscaled.curves)->sample_traces(curve_coordinates).value();

    for (auto const [actual_sample, expected_sample] : std::views::zip(actual, expected))
    {
        EXPECT_NEAR(actual_sample.gain, expected_sample.gain, tolerance);
        EXPECT_NEAR(actual_sample.differential_sensitivity, expected_sample.differential_sensitivity, tolerance);
        EXPECT_NEAR(actual_sample.transfer_elasticity.value(), expected_sample.transfer_elasticity.value(), tolerance);
    }
}

// the limits are the boundary values of the authored parameter
INSTANTIATE_TEST_SUITE_P(curves, retained_target_input_scale_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity),
        Values(1.0 / model::soft_limit, 0.5, 2.0, model::soft_limit)));
static_assert(model::curves_count == 4, "update retained_target_input_scale_test_t");

TEST_F(retained_target_integration_test_t, reports_critical_point_of_curve)
{
    auto const curves = model::curves_t{};
    auto const sync_speed = std::get<0>(curves.configs).specific.sync_speed.value();

    EXPECT_THAT(retain(curves)->critical_points(), Contains(sync_speed));
}

TEST_F(retained_target_integration_test_t, reports_critical_point_of_scaled_curve_at_physical_input)
{
    auto curves = model::curves_t{};
    auto& config = std::get<0>(curves.configs);
    config.common.scale.input.value(4.0);

    EXPECT_THAT(retain(curves)->critical_points(), Contains(config.specific.sync_speed.value() / 4));
}

TEST_F(retained_target_integration_test_t, sensitivity_rejects_coordinate_before_first_query)
{
    auto const retained = retain(author(model::curve_id_t::synchronous, interpretation_t::sensitivity).curves);
    auto const coordinate = first_query / 2;

    EXPECT_EQ(retained->sample_traces(coordinates_t{1, coordinate}),
        evaluation_failure(target::curve_target_error_t<scalar_t>{
            .reason = target::curve_target_error_reason_t::coordinate_before_first_query,
            .operation = target::curve_target_operation_t::gain,
            .coordinate = coordinate}));
}

// a gain is not integrated, so its accuracy does not depend on a first query
TEST_F(retained_target_integration_test_t, gain_accepts_coordinate_before_first_query)
{
    auto const retained = retain(author(model::curve_id_t::synchronous, interpretation_t::gain).curves);

    EXPECT_TRUE(retained->sample_traces(coordinates_t{first_query / 2}));
}

TEST_F(retained_target_integration_test_t, rejected_config_keeps_its_error)
{
    auto curves = model::curves_t{};
    std::get<0>(curves.configs).common.offset.begin.value(1.0);

    auto const retained = sut_t::create_builder()(curves);

    ASSERT_FALSE(retained);
    EXPECT_EQ(retained.error(),
        (sut_t::builder_t::error_t{.detail = model::construction::curve_admission_error_t::unsupported_shaping}));
}

// The slope of the transfer passes the limit of the gain on its way up, and that is not suppressed. At the midpoint,
// the gain is the geometric mean of its limits, and the elasticity of the transfer is one more than the gain's.
TEST_F(retained_target_integration_test_t, differential_sensitivity_overshoots_limit_of_gain)
{
    auto const profile = author(model::curve_id_t::smooth_gain, interpretation_t::gain);
    auto const& config = std::get<static_cast<std::size_t>(model::curve_id_t::smooth_gain)>(profile.curves.configs);
    auto const limit = config.specific.g_f.value();
    auto const gain = std::sqrt(config.specific.g_t.value() * limit);
    auto const elasticity = 1 + config.specific.elasticity.value();
    ASSERT_GT(elasticity * gain, limit);

    auto const actual = sample_one(*retain(profile.curves), config.specific.v_50.value());

    EXPECT_DOUBLE_EQ(actual.gain, gain);
    EXPECT_DOUBLE_EQ(actual.differential_sensitivity, elasticity * gain);
    EXPECT_DOUBLE_EQ(actual.transfer_elasticity.value(), elasticity);
}

// Positioning the floor at zero leaves a stretch where the gain rounds to zero before its slope does. The other traces
// are still valid there.
TEST_F(retained_target_integration_test_t, zero_gain_leaves_only_elasticity_undefined)
{
    auto profile = author(model::curve_id_t::synchronous, interpretation_t::gain);
    auto& anchor = std::get<0>(profile.curves.configs).common.anchor;
    anchor.mode.value(model::anchor_mode_t::fixed);
    anchor.height.value(0.0);

    auto const samples = retain(profile.curves)->sample_traces(coordinates_t{0, 1e-3, 5});

    ASSERT_TRUE(samples);
    EXPECT_THAT(*samples,
        ElementsAre(sample_t{.gain = 0, .differential_sensitivity = 0, .transfer_elasticity = std::nullopt},
            AllOf(Field(&sample_t::gain, 0), Field(&sample_t::differential_sensitivity, Gt(0)),
                Field(&sample_t::transfer_elasticity, Eq(std::nullopt))),
            Field(&sample_t::transfer_elasticity, Ne(std::nullopt))));
}

// This curve is well defined, but its gain is too large for the runtime format. It can be drawn and not applied.
struct retained_target_unrepresentable_gain_test_t : retained_target_integration_test_t,
                                                     WithParamInterface<curves::curve_interpretation_t>
{
    using spline_error_t = spline::spline_construction_error_t<x_t>;

    model::profile_t profile;

    retained_target_unrepresentable_gain_test_t()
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

TEST_P(retained_target_unrepresentable_gain_test_t, only_the_spline_is_refused)
{
    auto gain = gain_t{};
    gain.extend_final_tangent.y0 = gain_t::y_t{1};
    auto const before = gain;

    auto const quality = retain(profile.curves)->compile_gain(gain);

    ASSERT_FALSE(quality);
    ASSERT_TRUE(std::holds_alternative<spline_error_t>(quality.error().detail));
    EXPECT_EQ(std::get<spline_error_t>(quality.error().detail).reason,
        spline::spline_construction_error_reason_t::gain_anchor_not_representable);
    EXPECT_EQ(gain, before);
}

TEST_P(retained_target_unrepresentable_gain_test_t, refusal_is_the_one_that_the_compiler_reports)
{
    auto const compiled = compile(profile);
    auto gain = gain_t{};
    auto const quality = retain(profile.curves)->compile_gain(gain);

    ASSERT_FALSE(compiled);
    ASSERT_FALSE(quality);
    EXPECT_EQ(std::get<spline_error_t>(quality.error().detail),
        std::get<spline_error_t>(std::get<1>(compiled.error()).detail));
}

TEST_P(retained_target_unrepresentable_gain_test_t, target_can_be_sampled_before_and_after_refusal)
{
    auto const retained = retain(profile.curves);
    ASSERT_GT(sample_one(*retained, domain_end).gain, spline_policy_t::y_limit);
    auto const before = retained->sample_traces(scattered_coordinates());
    ASSERT_TRUE(before);
    auto gain = gain_t{};
    ASSERT_FALSE(retained->compile_gain(gain));

    EXPECT_EQ(retained->sample_traces(scattered_coordinates()), before);
}

INSTANTIATE_TEST_SUITE_P(interpretations, retained_target_unrepresentable_gain_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// --------------------------------------------------------------------------------------------------------------------
// injected curves
//
// No config can describe these yet. Only the curve factory is replaced, so every other stage and its policy is the one
// that the composition roots chose.
// --------------------------------------------------------------------------------------------------------------------

struct retained_target_injected_curve_fixture_t : retained_target_integration_test_t
{
    template <typename curve_t> struct injected_curve_factory_t
    {
        using error_t = model::authored_curve_error_t;

        curve_t curve;

        auto operator()(auto const&) const -> std::expected<curve_t, error_t> { return curve; }
    };

    using production_target_builder_t = target_composition_t::builder_t;
    using production_curve_builder_t = production_target_builder_t::curve_builder_t;

    template <typename curve_t>
    using target_builder_t = model::construction::interpreted_target_builder_t<scalar_t,
        model::construction::authored_curve_builder_t<scalar_t, production_curve_builder_t::curve_admitter_t,
            injected_curve_factory_t<curve_t>, production_curve_builder_t::input_builder_t,
            production_curve_builder_t::output_builder_t>,
        production_target_builder_t::critical_point_builder_t, production_target_builder_t::gain_target_builder_t,
        production_target_builder_t::sensitivity_target_builder_t>;

    template <typename curve_t>
    using retained_builder_t = construction::retained_target_builder_t<spline_policy_t, target_builder_t<curve_t>,
        sut_t::builder_t::trace_sampler_t, sut_t::builder_t::gain_fitter_t>;

    struct built_t
    {
        retained_t retained;
        gain_t gain{};
        compiler_t::quality_report_t quality;
        std::function<scalar_t(scalar_t)> authored;
    };

    template <typename curve_t> static auto create_target_builder(curve_t curve) -> target_builder_t<curve_t>
    {
        auto const production = target_composition_t::create_builder();
        return {
            .build_curve = {
                .admit_curves = production.build_curve.admit_curves,
                .create_curve = {std::move(curve)},
                .shape_input = production.build_curve.shape_input,
                .shape_curve = production.build_curve.shape_curve,
            },
            .build_critical_points = production.build_critical_points,
            .build_gain_target = production.build_gain_target,
            .build_sensitivity_target = production.build_sensitivity_target,
        };
    }

    template <typename curve_t> static auto create_retained_builder(curve_t curve) -> retained_builder_t<curve_t>
    {
        auto const production = sut_t::create_builder();
        return {
            .build_target = create_target_builder(std::move(curve)),
            .sample = production.sample,
            .fit_gain = production.fit_gain,
        };
    }

    static auto interpret(interpretation_t interpretation, scalar_t input_scale = 1) -> model::curves_t
    {
        auto curves = model::curves_t{};
        auto& config = std::get<0>(curves.configs);
        config.interpretation.value(interpretation);
        config.common.scale.input.value(input_scale);
        return curves;
    }

    template <typename curve_t> static auto retain_curve(curve_t curve, interpretation_t interpretation) -> retained_t
    {
        return create_retained_builder(std::move(curve))(interpret(interpretation)).value();
    }

    template <typename curve_t>
    using gain_compiler_t
        = construction::gain_compiler_t<spline_policy_t, target_builder_t<curve_t>, sut_t::builder_t::gain_fitter_t>;

    template <typename curve_t> static auto create_gain_compiler(curve_t curve) -> gain_compiler_t<curve_t>
    {
        return {.build_target = create_target_builder(std::move(curve)),
            .fit_gain = spline_composition_t::create_gain_fitter()};
    }

    // keeps the target of a curve, and compiles the same curve with the ordinary compiler
    template <typename curve_t>
    static auto build(curve_t curve, interpretation_t interpretation, scalar_t input_scale = 1) -> built_t
    {
        auto const curves = interpret(interpretation, input_scale);
        auto gain = gain_t{};
        auto const quality = create_gain_compiler(curve)(gain, curves);
        return {
            .retained = create_retained_builder(curve)(curves).value(),
            .gain = gain,
            .quality = quality.value(),
            .authored = [=](scalar_t v) { return curve(input_scale * v); },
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
        return shaping::onset_fade_curve_t<fade_t, warped_t>{fade_t::construct(begin, domain_end).value(),
            warped_t{warp_t::construct(begin, width, {}).value(), std::move(curve)}};
    }
};

struct injected_curve_case_t
{
    using fixture_t = retained_target_injected_curve_fixture_t;

    char const* name;
    fixture_t::built_t (*build)(curves::curve_interpretation_t);
};

struct retained_target_injected_curve_test_t
    : retained_target_injected_curve_fixture_t,
      WithParamInterface<std::tuple<injected_curve_case_t, curves::curve_interpretation_t>>
{
    interpretation_t const interpretation = std::get<1>(GetParam());
    built_t const built = std::get<0>(GetParam()).build(interpretation);
};

TEST_P(retained_target_injected_curve_test_t, fits_same_spline_as_compiler)
{
    auto gain = gain_t{};
    auto const quality = built.retained->compile_gain(gain);

    EXPECT_EQ(gain, built.gain);
    EXPECT_EQ(quality, (gain_result_t{built.quality}));
}

// a gain is the authored function, and a sensitivity has it as the slope of its transfer
TEST_P(retained_target_injected_curve_test_t, follows_authored_function)
{
    auto const coordinates = coordinates_t{first_query, 1e-9, 0.1, 1, 16, 17, 40, 255, domain_end};
    auto const samples = built.retained->sample_traces(coordinates);
    ASSERT_TRUE(samples);

    auto expected = std::vector<scalar_t>{};
    std::ranges::transform(coordinates, std::back_inserter(expected), built.authored);
    auto actual = std::vector<scalar_t>{};
    std::ranges::transform(*samples, std::back_inserter(actual),
        interpretation == interpretation_t::gain ? &sample_t::gain : &sample_t::differential_sensitivity);
    EXPECT_EQ(actual, expected);
}

// The authored slope at the origin may be infinite, but the traces have limits there. The elasticity has one only if
// the gain is positive.
TEST_P(retained_target_injected_curve_test_t, traces_are_regular_at_origin)
{
    auto const limit = built.authored(0);

    EXPECT_EQ(sample_one(*built.retained, 0),
        (sample_t{.gain = limit,
            .differential_sensitivity = limit,
            .transfer_elasticity = limit > 0 ? std::optional{scalar_t{1}} : std::nullopt}));
}

auto injected_curve_cases() -> std::vector<injected_curve_case_t>
{
    using fixture_t = retained_target_injected_curve_fixture_t;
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
        {"power_law_tenth_least_input_scale",
            [](auto how) { return fixture_t::build(fixture_t::power_law(0.1), how, 1.0 / model::soft_limit); }},
        {"power_law_tenth_greatest_input_scale",
            [](auto how) { return fixture_t::build(fixture_t::power_law(0.1), how, model::soft_limit); }},
        {"power_law_hundredth_greatest_input_scale",
            [](auto how) { return fixture_t::build(fixture_t::power_law(0.01), how, model::soft_limit); }},
        {"power_law_cubic_input_scale",
            [](auto how) {
                return fixture_t::build(power_law_t::construct({.unit_speed = 100, .power = 3}).value(), how, 2);
            }},
        {"expm1_input_scale",
            [](auto how) { return fixture_t::build(expm1_t::construct({.speed_scale = 100}).value(), how, 0.5); }},
        {"reversed_hyperbola_input_scale",
            [](auto how) {
                return fixture_t::build(
                    reversed_hyperbola_t::construct({.pole_speed = 1024, .numerator = 512}).value(), how, 2);
            }},
        {"synchronous_cusp_input_scale",
            [](auto how) { return fixture_t::build(fixture_t::synchronous(5, 1), how, 3); }},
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
INSTANTIATE_TEST_SUITE_P(curves, retained_target_injected_curve_test_t,
    Combine(ValuesIn(injected_curve_cases()),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));

// Input scales that leave no usable curve over the whole physical domain. Nothing is clipped or drawn unscaled.
struct input_scale_failure_case_t
{
    using fixture_t = retained_target_injected_curve_fixture_t;
    using error_t = model::construction::common_output_error_t;

    // what the preview and the compiler each report, or nothing if there is a result
    struct errors_t
    {
        std::optional<error_t> retained;
        std::optional<error_t> compiled;

        constexpr auto operator==(errors_t const&) const noexcept -> bool = default;
    };

    char const* name;
    errors_t (*build)(curves::curve_interpretation_t);
    error_t expected;
};

struct retained_target_input_scale_failure_test_t
    : retained_target_injected_curve_fixture_t,
      WithParamInterface<std::tuple<input_scale_failure_case_t, curves::curve_interpretation_t>>
{
    using error_t = input_scale_failure_case_t::error_t;
    using errors_t = input_scale_failure_case_t::errors_t;

    template <typename curve_t>
    static auto build_errors(curve_t curve, interpretation_t interpretation, scalar_t input_scale) -> errors_t
    {
        auto const curves = interpret(interpretation, input_scale);
        auto gain = gain_t{};
        return {
            .retained = error_of(create_retained_builder(curve)(curves)),
            .compiled = error_of(create_gain_compiler(curve)(gain, curves)),
        };
    }

private:
    static auto error_of(auto const& result) -> std::optional<error_t>
    {
        if (result) return std::nullopt;
        return std::get<error_t>(result.error().detail);
    }
};

TEST_P(retained_target_input_scale_failure_test_t, is_reported_by_preview_and_compiler)
{
    auto const& [failure, interpretation] = GetParam();

    EXPECT_EQ(failure.build(interpretation), (errors_t{.retained = failure.expected, .compiled = failure.expected}));
}

auto input_scale_failure_cases() -> std::vector<input_scale_failure_case_t>
{
    using fixture_t = retained_target_input_scale_failure_test_t;
    using reversed_hyperbola_t = curves::reversed_hyperbola_t<fixture_t::scalar_t>;
    using expm1_t = curves::expm1_t<fixture_t::scalar_t>;
    using enum model::construction::common_output_error_t;

    return {
        // the scaled end of the domain is exactly the pole
        {"domain_end_reaches_pole",
            [](auto how) {
                return fixture_t::build_errors(
                    reversed_hyperbola_t::construct({.pole_speed = 512, .numerator = 512}).value(), how, 2);
            },
            domain_end_outside_domain},
        {"domain_end_far_past_pole",
            [](auto how) {
                return fixture_t::build_errors(
                    reversed_hyperbola_t::construct({.pole_speed = 512, .numerator = 512}).value(), how,
                    model::soft_limit);
            },
            domain_end_outside_domain},
        {"output_overflows_before_domain_end",
            [](auto how) {
                return fixture_t::build_errors(
                    expm1_t::construct({.speed_scale = 100}).value(), how, model::soft_limit);
            },
            scaled_domain_end_not_representable},
    };
}
INSTANTIATE_TEST_SUITE_P(curves, retained_target_input_scale_failure_test_t,
    Combine(ValuesIn(input_scale_failure_cases()),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));

// the largest scale that leaves the end of the domain below the pole
TEST_F(retained_target_injected_curve_fixture_t, scaled_domain_can_end_at_last_input_of_curve)
{
    using reversed_hyperbola_t = curves::reversed_hyperbola_t<scalar_t>;
    auto const curve = reversed_hyperbola_t::construct({.pole_speed = 512, .numerator = 512}).value();
    auto const input_scale = std::nextafter(scalar_t{2}, scalar_t{0});
    ASSERT_EQ(input_scale * domain_end, curve.input_domain().last());

    EXPECT_TRUE(create_retained_builder(curve)(interpret(interpretation_t::gain, input_scale)));
}

// The slope of a fractional power is infinite at the origin. Raising the curve to a positive floor gives it an
// elasticity there, which still must not come from that slope.
TEST_F(retained_target_injected_curve_fixture_t, positive_gain_with_singular_slope_has_unit_elasticity_at_origin)
{
    auto curves = interpret(interpretation_t::gain);
    auto& anchor = std::get<0>(curves.configs).common.anchor;
    anchor.mode.value(model::anchor_mode_t::fixed);
    anchor.height.value(2.0);

    auto const retained = create_retained_builder(power_law(0.5))(curves);

    ASSERT_TRUE(retained);
    EXPECT_EQ(sample_one(**retained, 0),
        (sample_t{.gain = 2, .differential_sensitivity = 2, .transfer_elasticity = scalar_t{1}}));
}

// Quadrature has to search for each step, and stops before it has found them all.
struct retained_target_integration_warning_test_t : retained_target_injected_curve_fixture_t
{
    // rises by 1 in many equal steps without reporting any of them
    struct staircase_t
    {
        using scalar_t = retained_target_integration_warning_test_t::scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        static constexpr auto step_count = scalar_t{200};

        auto operator()(scalar_t x) const -> scalar_t
        {
            return 1 + std::floor(x * step_count / domain_end) / step_count;
        }
        auto operator()(jet_t x) const -> jet_t { return {(*this)(primal(x)), scalar_t{0}}; }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return curves::input_domain_t<scalar_t>::full();
        }
        auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };

    built_t const built = build(staircase_t{}, interpretation_t::sensitivity);
};

TEST_F(retained_target_integration_warning_test_t, is_the_one_that_the_compiler_reports)
{
    ASSERT_TRUE(built.quality.integration_warning());
    EXPECT_EQ(built.retained->integration_warning(), built.quality.integration_warning());
}

TEST_F(retained_target_integration_warning_test_t, does_not_prevent_sampling)
{
    EXPECT_TRUE(built.retained->sample_traces(scattered_coordinates()));
}

// --------------------------------------------------------------------------------------------------------------------
// known traces
//
// f(v) = (v/10)^p. As a gain, S = (1 + p)f. As a sensitivity, G = f/(1 + p). Either way, E_T = 1 + p.
// --------------------------------------------------------------------------------------------------------------------

struct known_trace_case_t
{
    char const* name;
    float_t power;
    float_t coordinate;
};

struct retained_target_known_trace_test_t
    : retained_target_injected_curve_fixture_t,
      WithParamInterface<std::tuple<known_trace_case_t, curves::curve_interpretation_t>>
{
    scalar_t const power = std::get<0>(GetParam()).power;
    scalar_t const coordinate = std::get<0>(GetParam()).coordinate;
    bool const integrated = std::get<1>(GetParam()) == interpretation_t::sensitivity;

    scalar_t const authored = std::pow(coordinate / 10, power);
    scalar_t const elasticity = 1 + power;
    scalar_t const gain = integrated ? authored / elasticity : authored;

    // integration promises an absolute gain error, and everything else only rounds
    static constexpr auto rounding = 32 * std::numeric_limits<scalar_t>::epsilon();
    scalar_t const relative_gain_error
        = rounding + (integrated ? target_policy_t::sensitivity_gain_tolerance / gain : 0);

    sample_t const sample = sample_one(*retain_curve(power_law(power), std::get<1>(GetParam())), coordinate);
};

TEST_P(retained_target_known_trace_test_t, gain_matches)
{
    EXPECT_NEAR(sample.gain, gain, relative_gain_error * gain);
}

TEST_P(retained_target_known_trace_test_t, differential_sensitivity_matches)
{
    auto const expected = integrated ? authored : elasticity * authored;
    EXPECT_NEAR(sample.differential_sensitivity, expected, rounding * expected);
}

// an error in the gain changes the elasticity in proportion
TEST_P(retained_target_known_trace_test_t, transfer_elasticity_matches)
{
    EXPECT_NEAR(sample.transfer_elasticity.value(), elasticity, 2 * relative_gain_error * elasticity);
}

known_trace_case_t const known_trace_cases[] = {
    {"constant_low", 0, 0.1},
    {"constant_end", 0, 256},
    {"tenth_low", 0.1, 0.1},
    {"tenth_end", 0.1, 256},
    {"square_root_low", 0.5, 0.1},
    {"square_root_end", 0.5, 256},
    {"linear_low", 1, 0.1},
    {"linear_end", 1, 256},
    {"cubic_low", 3, 0.1},
    {"cubic_end", 3, 256},
};
INSTANTIATE_TEST_SUITE_P(powers, retained_target_known_trace_test_t,
    Combine(ValuesIn(known_trace_cases),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));

// A small power is steepest at the origin, where quadrature needs the most depth. Its mean is known exactly.
struct retained_target_fractional_origin_test_t : retained_target_injected_curve_fixture_t, WithParamInterface<float_t>
{};

TEST_P(retained_target_fractional_origin_test_t, integrates_sensitivity_within_policy_tolerance)
{
    auto const power = GetParam();
    auto const coordinates = coordinates_t{first_query, 1e-12, 1e-6, 1e-3, 1, 100, domain_end};
    auto const samples = retain_curve(power_law(power), interpretation_t::sensitivity)->sample_traces(coordinates);
    ASSERT_TRUE(samples);

    auto max_error = scalar_t{};
    for (auto const [coordinate, sample] : std::views::zip(coordinates, *samples))
    {
        auto const expected = std::pow(coordinate / 10, power) / (power + 1);
        max_error = std::max(max_error, std::abs(sample.gain - expected));
    }
    EXPECT_LE(max_error, target_policy_t::sensitivity_gain_tolerance);
}

// Scaling the input of a power multiplies it by s^p, which makes the origin steeper.
TEST_P(retained_target_fractional_origin_test_t, integrates_input_scaled_sensitivity_within_policy_tolerance)
{
    static constexpr auto input_scale = scalar_t{4};
    auto const power = GetParam();
    auto const coordinates = coordinates_t{first_query, 1e-12, 1e-6, 1e-3, 1, 100, domain_end};
    auto const retained
        = create_retained_builder(power_law(power))(interpret(interpretation_t::sensitivity, input_scale));
    ASSERT_TRUE(retained);
    auto const samples = (*retained)->sample_traces(coordinates);
    ASSERT_TRUE(samples);

    auto max_error = scalar_t{};
    for (auto const [coordinate, sample] : std::views::zip(coordinates, *samples))
    {
        auto const expected = std::pow(input_scale * coordinate / 10, power) / (power + 1);
        max_error = std::max(max_error, std::abs(sample.gain - expected));
    }
    EXPECT_LE(max_error, target_policy_t::sensitivity_gain_tolerance);
}

INSTANTIATE_TEST_SUITE_P(powers, retained_target_fractional_origin_test_t, Values(0.01, 0.1, 0.25, 0.5));

// --------------------------------------------------------------------------------------------------------------------
// what each operation costs
// --------------------------------------------------------------------------------------------------------------------

// counts how often the authored curve is evaluated and copied, across every copy of it
struct retained_target_cost_test_t : retained_target_injected_curve_fixture_t,
                                     WithParamInterface<curves::curve_interpretation_t>
{
    struct counts_t
    {
        int_t evaluations = 0;
        int_t copies = 0;
    };

    struct counting_curve_t
    {
        using scalar_t = retained_target_cost_test_t::scalar_t;
        using curve_t = curves::power_law_t<scalar_t>;

        curve_t curve;
        std::shared_ptr<counts_t> counts;

        counting_curve_t(curve_t curve, std::shared_ptr<counts_t> counts)
            : curve{std::move(curve)}, counts{std::move(counts)}
        {}
        counting_curve_t(counting_curve_t const& other) : curve{other.curve}, counts{other.counts} { ++counts->copies; }
        counting_curve_t(counting_curve_t&&) noexcept = default;

        template <typename value_t> auto operator()(value_t x) const -> value_t
        {
            ++counts->evaluations;
            return curve(x);
        }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return curve.input_domain(); }
        auto critical_points() const -> std::vector<scalar_t> { return curve.critical_points(); }
    };

    std::shared_ptr<counts_t> const counts = std::make_shared<counts_t>();
    retained_t const retained = retain_curve(counting_curve_t{power_law(0.1), counts}, GetParam());
    counts_t const construction = *counts;

    auto count_evaluations(coordinates_t const& coordinates) const -> int_t
    {
        auto const before = counts->evaluations;
        EXPECT_TRUE(retained->sample_traces(coordinates));
        return counts->evaluations - before;
    }
};

TEST_P(retained_target_cost_test_t, sampling_an_interval_costs_the_same_after_another_interval)
{
    auto const first = count_evaluations({1, 2, 3});
    count_evaluations({100, 200});

    EXPECT_EQ(count_evaluations({1, 2, 3}), first);
}

TEST_P(retained_target_cost_test_t, no_operation_copies_the_target)
{
    auto gain = gain_t{};
    ASSERT_TRUE(retained->sample_traces(scattered_coordinates()));
    ASSERT_TRUE(retained->compile_gain(gain));

    EXPECT_EQ(counts->copies, construction.copies);
}

// a gain needs one jet, and a sensitivity one residual integral and its integrand
TEST_P(retained_target_cost_test_t, one_sample_evaluates_the_curve_only_near_its_coordinate)
{
    static constexpr auto rule_nodes = int_t{15};
    auto const expected = GetParam() == interpretation_t::gain ? int_t{1} : rule_nodes + 1;

    EXPECT_EQ(count_evaluations({100}), expected);
}

INSTANTIATE_TEST_SUITE_P(interpretations, retained_target_cost_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// --------------------------------------------------------------------------------------------------------------------
// evaluation failures
// --------------------------------------------------------------------------------------------------------------------

struct retained_target_defect_fixture_t : retained_target_injected_curve_fixture_t
{
    // constant curve that is not a number over one interval, which may be a single point
    struct defective_curve_t
    {
        using scalar_t = retained_target_defect_fixture_t::scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        scalar_t first;
        scalar_t last;
        std::vector<scalar_t> points{};

        auto operator()(scalar_t x) const -> scalar_t
        {
            return first <= x && x <= last ? std::numeric_limits<scalar_t>::quiet_NaN() : scalar_t{1};
        }
        auto operator()(jet_t x) const -> jet_t { return {(*this)(primal(x)), scalar_t{0}}; }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return {scalar_t{0}, std::numeric_limits<scalar_t>::max()};
        }
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    using construction_error_t = sut_t::builder_t::error_t;
};

struct retained_target_isolated_defect_test_t : retained_target_defect_fixture_t,
                                                WithParamInterface<curves::curve_interpretation_t>
{
    // neither quadrature nor fitting samples a constant here, so only a trace can find it
    static constexpr auto defect = scalar_t{77.7};
    static constexpr auto error = curve_error_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = defect,
    };

    defective_curve_t curve{.first = defect, .last = defect};
};

TEST_P(retained_target_isolated_defect_test_t, evaluation_failure_replaces_the_whole_batch)
{
    auto const retained = retain_curve(curve, GetParam());

    EXPECT_EQ(retained->sample_traces(coordinates_t{1, defect, 2}), evaluation_failure(error));
}

TEST_P(retained_target_isolated_defect_test_t, target_is_still_usable_after_evaluation_failure)
{
    auto const retained = retain_curve(curve, GetParam());
    ASSERT_FALSE(retained->sample_traces(coordinates_t{defect}));
    auto gain = gain_t{};

    EXPECT_TRUE(retained->sample_traces(coordinates_t{1, 2}));
    EXPECT_TRUE(retained->compile_gain(gain));
}

// the curve is nested in its input scale, which checks its points before it maps them
TEST_P(retained_target_isolated_defect_test_t, invalid_critical_point_fails_construction)
{
    curve.points = {1, std::numeric_limits<scalar_t>::quiet_NaN()};

    auto const retained = create_retained_builder(curve)(interpret(GetParam()));

    ASSERT_FALSE(retained);
    EXPECT_EQ(retained.error(),
        (construction_error_t{.detail = shaping::critical_point_error_t{shaping::critical_point_error_reason_t::nan,
                                  shaping::critical_point_origin_t::nested, 1}}));
}

INSTANTIATE_TEST_SUITE_P(interpretations, retained_target_isolated_defect_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

struct retained_target_wide_defect_test_t : retained_target_defect_fixture_t
{
    defective_curve_t const curve{.first = 100, .last = 160};
};

// a sensitivity is integrated first, so a defect that covers quadrature nodes leaves no target
TEST_F(retained_target_wide_defect_test_t, evaluation_failure_during_integration_fails_construction)
{
    auto const retained = create_retained_builder(curve)(interpret(interpretation_t::sensitivity));

    ASSERT_FALSE(retained);
    ASSERT_TRUE(std::holds_alternative<curve_error_t>(retained.error().detail));
    EXPECT_EQ(std::get<curve_error_t>(retained.error().detail).reason, shaping::curve_evaluation_error_t::nan);
}

// a gain is first evaluated there when a spline is fitted to it
TEST_F(retained_target_wide_defect_test_t, evaluation_failure_during_fitting_is_not_a_spline_failure)
{
    auto gain = gain_t{};
    auto const quality = retain_curve(curve, interpretation_t::gain)->compile_gain(gain);

    ASSERT_FALSE(quality);
    ASSERT_TRUE(std::holds_alternative<evaluation_error_t>(quality.error().detail));
    EXPECT_TRUE(std::holds_alternative<curve_error_t>(std::get<evaluation_error_t>(quality.error().detail).detail));
}

} // namespace
} // namespace crv::pipeline::configuration
