// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_construction_corpus.hpp"
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/log_normal/log_normal_config.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp_config.hpp>
#include <crv/curves/smooth_gain/smooth_gain_config.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/model/curves.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/shaping/domain_warp_curve.hpp>
#include <crv/shaping/input_affine_curve.hpp>
#include <crv/shaping/onset_fade_curve.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/shaping/transforms/input_affine.hpp>
#include <crv/shaping/transforms/onset_fade.hpp>
#include <crv/transitions/nast.hpp>
#include <crv/transitions/smoothstep.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <expected>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

namespace crv::performance {
namespace {

using scalar_t = float_t;

constexpr auto domain_end
    = scalar_t{construction_graph_t<model::authored_curve_factory_t<scalar_t>>::policy_t::domain_end};

// ====================================================================================================================
// Registered curves
// ====================================================================================================================

/// output shaping that production already composes
struct output_shaping_t
{
    scalar_t scale = 1;
    std::optional<scalar_t> fixed_height{};
};

/// sets an authored parameter, which would otherwise clamp silently and measure a different case
template <typename param_t> auto author(param_t& param, typename param_t::value_t value) -> void
{
    if (param.value(value)) throw std::runtime_error{std::format("corpus value is outside {}", param.name())};
}

auto author_shaping(model::common_curve_config_t& common, output_shaping_t const& shaping) -> void
{
    author(common.scale.output, shaping.scale);
    if (!shaping.fixed_height) return;
    author(common.anchor.mode, model::anchor_mode_t::fixed);
    author(common.anchor.height, *shaping.fixed_height);
}

auto describe_shaping(output_shaping_t const& shaping) -> std::string
{
    auto result = std::string{};
    if (shaping.scale != scalar_t{1}) result += std::format(", output scale {}", shaping.scale);
    if (shaping.fixed_height) result += std::format(", fixed anchor {}", *shaping.fixed_height);
    return result;
}

/// creates a case that the production curve factory constructs from its config
template <typename config_t>
auto create_registered_case(std::string name, std::string parameters, config_t const& config,
    output_shaping_t const& shaping) -> construction_case_t
{
    static constexpr auto index = tuple::index_v<config_t, model::curve_configs_t>;

    auto curves = model::curves_t{};
    curves.active.value(static_cast<model::curve_id_t>(index));
    std::get<index>(curves.configs).specific = config;
    author_shaping(std::get<index>(curves.configs).common, shaping);

    return {
        .name = std::move(name),
        .parameters = std::move(parameters) + describe_shaping(shaping),
        .wiring = case_wiring_t::production,
        .measure =
            [curves = std::move(curves)](
                interpretation_t interpretation, measurement_settings_t const& settings) mutable {
                std::get<index>(curves.configs).interpretation.value(interpretation);
                return measure_construction(model::authored_curve_factory_t<scalar_t>{}, curves, settings);
            },
    };
}

auto create_synchronous_config(curves::synchronous_params_t<scalar_t> const& params) -> curves::synchronous_config_t
{
    auto config = curves::synchronous_config_t{};
    author(config.motivity, params.motivity);
    author(config.gamma, params.gamma);
    author(config.smooth, params.smooth);
    author(config.sync_speed, params.sync_speed);
    return config;
}

auto describe(curves::synchronous_params_t<scalar_t> const& params) -> std::string
{
    return std::format("motivity {}, gamma {}, smooth {}, sync speed {}", params.motivity, params.gamma, params.smooth,
        params.sync_speed);
}

auto synchronous(char const* label, curves::synchronous_params_t<scalar_t> const& params,
    output_shaping_t const& shaping = {}) -> construction_case_t
{
    return create_registered_case(
        std::format("synchronous/{}", label), describe(params), create_synchronous_config(params), shaping);
}

auto smooth_gain(char const* label, curves::smooth_gain_params_t<scalar_t> const& params,
    output_shaping_t const& shaping = {}) -> construction_case_t
{
    auto config = curves::smooth_gain_config_t{};
    author(config.g_t, params.g_t);
    author(config.g_f, params.g_f);
    author(config.v_50, params.v_50);
    author(config.elasticity, params.elasticity);
    return create_registered_case(std::format("smooth_gain/{}", label),
        std::format("g_t {}, g_f {}, v_50 {}, elasticity {}", params.g_t, params.g_f, params.v_50, params.elasticity),
        config, shaping);
}

// authored parameters; curves::log_normal_params_t holds values derived from them
struct log_normal_authoring_t
{
    scalar_t baseline;
    scalar_t limit;
    scalar_t accel_peak;
    scalar_t max_accel;
};

auto log_normal(char const* label, log_normal_authoring_t const& params, output_shaping_t const& shaping = {})
    -> construction_case_t
{
    auto config = curves::log_normal_config_t{};
    author(config.baseline, params.baseline);
    author(config.limit, params.limit);
    author(config.accel_peak, params.accel_peak);
    author(config.max_accel, params.max_accel);
    return create_registered_case(std::format("log_normal/{}", label),
        std::format("baseline {}, limit {}, accel peak {}, max accel {}", params.baseline, params.limit,
            params.accel_peak, params.max_accel),
        config, shaping);
}

/// creates one case for each profile
auto append_saturating_ramps(std::vector<construction_case_t>& cases, char const* label, scalar_t baseline,
    scalar_t limit, scalar_t slope, scalar_t sharpness) -> void
{
    using enum curves::saturating_ramp_profile_t;
    for (auto const profile : {arctan, tanh, exponential})
    {
        auto config = curves::saturating_ramp_config_t{};
        author(config.baseline, baseline);
        author(config.limit, limit);
        author(config.slope, slope);
        author(config.sharpness, sharpness);
        author(config.profile, profile);
        auto const profile_name = reflection::to_string(profile).value();
        cases.push_back(create_registered_case(std::format("saturating_ramp/{}_{}", profile_name, label),
            std::format("{} profile, baseline {}, limit {}, slope {}, sharpness {}", profile_name, baseline, limit,
                slope, sharpness),
            config, {}));
    }
}

// ====================================================================================================================
// Injected curves
// ====================================================================================================================

/// reports a component's error under its name
template <typename error_t> auto reject(std::string_view component, error_t error)
{
    return std::unexpected{injected_curve_error_t{.component = component, .reason = static_cast<int_t>(error)}};
}

/// creates a fixed curve in place of the configured one
///
/// The gain compiler still selects a registered config, but only its interpretation and output shaping matter.
template <typename t_create_t> struct injected_curve_factory_t
{
    using error_t = injected_curve_error_t;

    t_create_t create;

    auto operator()(auto const&) const { return create(); }
};

/// creates a case from a callable that constructs its curve and reports the reason if it cannot
template <typename create_t>
auto create_injected_case(std::string name, std::string parameters, create_t create,
    output_shaping_t const& shaping = {}) -> construction_case_t
{
    auto curves = model::curves_t{};
    curves.active.value(model::curve_id_t{});
    author_shaping(std::get<0>(curves.configs).common, shaping);

    return {
        .name = std::move(name),
        .parameters = std::move(parameters) + describe_shaping(shaping),
        .wiring = case_wiring_t::injected,
        .measure =
            [curves = std::move(curves), create = std::move(create)](
                interpretation_t interpretation, measurement_settings_t const& settings) mutable {
                std::get<0>(curves.configs).interpretation.value(interpretation);
                return measure_construction(injected_curve_factory_t<create_t>{create}, curves, settings);
            },
    };
}

/// returns a callable that constructs a curve from its params
template <typename curve_t> auto creator(std::string_view component, typename curve_t::params_t params)
{
    return [=]() -> std::expected<curve_t, injected_curve_error_t> {
        auto result = curve_t::construct(params);
        if (!result) return reject(component, result.error());
        return *std::move(result);
    };
}

/// returns a callable that constructs a registered curve the way production does, from its config
///
/// The curve can then be composed with shaping that production does not wire yet.
template <typename config_t> auto authored_creator(config_t config)
{
    using curve_t = config_t::template curve_t<scalar_t>;
    return [=]() -> std::expected<curve_t, injected_curve_error_t> {
        auto result = model::authored_curve_factory_t<scalar_t>{}(config);
        if (!result) return reject("authored_curve_factory_t", result.error().index());
        return *std::move(result);
    };
}

auto power_law_creator(scalar_t power, scalar_t unit_speed = 10)
{
    return creator<curves::power_law_t<scalar_t>>("power_law_t", {.unit_speed = unit_speed, .power = power});
}

auto synchronous_creator(curves::synchronous_params_t<scalar_t> const& params)
{
    return authored_creator(create_synchronous_config(params));
}

// --------------------------------------------------------------------------------------------------------------------
// offsets
// --------------------------------------------------------------------------------------------------------------------

struct offset_shaping_t
{
    scalar_t begin;
    scalar_t width;
    scalar_t input_scale = 1;
};

using fade_t = shaping::transforms::onset_fade_t<scalar_t>;

/// composes input scale and a domain warp over the curve that a callable creates
template <typename transition_t, typename create_t> auto literal_offset(create_t create, offset_shaping_t offset)
{
    using curve_t = std::invoke_result_t<create_t const&>::value_type;
    using affine_t = shaping::transforms::input_affine_t<scalar_t>;
    using warp_t = shaping::transforms::domain_warp_t<scalar_t, transition_t>;
    using scaled_t = shaping::input_affine_curve_t<affine_t, curve_t>;
    using warped_t = shaping::domain_warp_curve_t<warp_t, scaled_t>;

    return [=]() -> std::expected<warped_t, injected_curve_error_t> {
        auto curve = create();
        if (!curve) return std::unexpected{curve.error()};
        auto const scale = affine_t::construct(offset.input_scale, 0);
        if (!scale) return reject("input_affine_t", scale.error());
        auto const warp = warp_t::construct(offset.begin, offset.width, {});
        if (!warp) return reject("domain_warp_t", warp.error());
        return warped_t{*warp, scaled_t{*scale, *std::move(curve)}};
    };
}

/// composes the onset fade over a literal offset, which is the agreed shape of a production offset
template <typename transition_t, typename create_t> auto faded_offset(create_t create, offset_shaping_t offset)
{
    auto create_literal = literal_offset<transition_t>(std::move(create), offset);
    using literal_t = std::invoke_result_t<decltype(create_literal) const&>::value_type;
    using faded_t = shaping::onset_fade_curve_t<fade_t, literal_t>;

    return [=]() -> std::expected<faded_t, injected_curve_error_t> {
        auto literal = create_literal();
        if (!literal) return std::unexpected{literal.error()};
        auto const fade = fade_t::construct(offset.begin, domain_end);
        if (!fade) return reject("onset_fade_t", fade.error());
        return faded_t{*fade, *std::move(literal)};
    };
}

using c1_t = transitions::smoothstep_t;
using cinfinity_t = transitions::nast_t;

template <typename transition_t> constexpr auto transition_name = std::string_view{};
template <> constexpr auto transition_name<c1_t> = std::string_view{"C1"};
template <> constexpr auto transition_name<cinfinity_t> = std::string_view{"NAST"};

/// creates a case with a faded offset
template <typename transition_t, typename create_t>
auto offset_case(char const* label, std::string_view curve, create_t create, offset_shaping_t offset)
    -> construction_case_t
{
    auto parameters
        = std::format("{}; begin {}, {} width {}", curve, offset.begin, transition_name<transition_t>, offset.width);
    if (offset.input_scale != scalar_t{1}) parameters += std::format(", input scale {}", offset.input_scale);
    return create_injected_case(std::format("offset/{}", label), std::move(parameters) + ", fade",
        faded_offset<transition_t>(std::move(create), offset));
}

template <typename transition_t>
auto power_law_offset(char const* label, scalar_t power, offset_shaping_t offset) -> construction_case_t
{
    return offset_case<transition_t>(
        label, std::format("PowerLaw unit speed 10, power {}", power), power_law_creator(power), offset);
}

template <typename transition_t>
auto synchronous_offset(char const* label, curves::synchronous_params_t<scalar_t> const& params,
    offset_shaping_t offset) -> construction_case_t
{
    return offset_case<transition_t>(
        label, std::format("Synchronous {}", describe(params)), synchronous_creator(params), offset);
}

// ====================================================================================================================
// Corpus
// ====================================================================================================================

auto append(std::vector<construction_case_t>& cases, std::vector<construction_case_t> added) -> void
{
    std::ranges::move(added, std::back_inserter(cases));
}

auto append_registered_cases(std::vector<construction_case_t>& cases) -> void
{
    append(cases,
        {
            synchronous("default", {1.5, 1, 0.5, 5}),
            synchronous("low_baseline", {1000, 1, 0.5, 5}),
            synchronous("sharpest_cusp", {1.5, 1, 1, 5}),
            synchronous("slow_rise", {1.5, 0.001, 0.5, 5}),
            synchronous("near_step", {1.5, 1000, 0.5, 5}),
            synchronous("near_step_wide_range", {1000, 1000, 0.0625, 200}, {.scale = 0.5}),
            synchronous("low_speed", {1.5, 1, 0.5, 0.001}),

            // shaped like the slowest target and the slowest spline of 8000 random authored settings
            synchronous("slow_target", {8, 0.15, 0.9, 27}, {.scale = 33}),
            synchronous("slow_spline", {1.05, 900, 0.5, 1.5}, {.scale = 50}),

            synchronous("zero_baseline", {1.5, 1, 0.5, 5}, {.scale = 3, .fixed_height = 0}),

            smooth_gain("default", {2.0 / 3, 1.5, 5, 1}),
            smooth_gain("low_baseline", {0.001, 10, 5, 1}),
            smooth_gain("slow_rise", {0.2, 5, 0.5, 0.5}),
            smooth_gain("near_step", {2.0 / 3, 1.5, 50, 1000}),
            smooth_gain("low_speed", {2.0 / 3, 1.5, 0.001, 1}),
            smooth_gain("zero_baseline", {2.0 / 3, 1.5, 5, 1}, {.scale = 3, .fixed_height = 0}),

            log_normal("default", {2.0 / 3, 1.5, 5, 0.2}),
            log_normal("zero_baseline", {0, 1.5, 5, 0.2}),
            log_normal("slow_rise", {0, 1.5, 5, 0.01}),
            log_normal("near_step", {0, 1.5, 50, 1000}),
            log_normal("wide_range", {0, 900, 5, 1000}),

            // its gain is too large for the runtime format, so production refuses the spline but not the target
            log_normal("unrepresentable", {0, 1000, 5, 1000}, {.scale = 2}),
        });

    append_saturating_ramps(cases, "default", 1, 1.5, 0.1, 1);
    append_saturating_ramps(cases, "early_bend", 0, 1.5, 0.1, 0.125);
    append_saturating_ramps(cases, "low_speed_corner", 0, 1.5, 1000, 16);
}

auto append_unregistered_cases(std::vector<construction_case_t>& cases) -> void
{
    auto const power_law = [](char const* label, scalar_t power, scalar_t unit_speed, output_shaping_t shaping = {}) {
        return create_injected_case(std::format("power_law/{}", label),
            std::format("unit speed {}, power {}", unit_speed, power), power_law_creator(power, unit_speed), shaping);
    };
    auto const expm1 = [](char const* label, scalar_t speed_scale) {
        return create_injected_case(std::format("expm1/{}", label), std::format("speed scale {}", speed_scale),
            creator<curves::expm1_t<scalar_t>>("expm1_t", {.speed_scale = speed_scale}));
    };
    auto const reversed_hyperbola = [](char const* label, scalar_t pole_speed, scalar_t numerator) {
        return create_injected_case(std::format("reversed_hyperbola/{}", label),
            std::format("pole speed {}, numerator {}", pole_speed, numerator),
            creator<curves::reversed_hyperbola_t<scalar_t>>(
                "reversed_hyperbola_t", {.pole_speed = pole_speed, .numerator = numerator}));
    };

    append(cases,
        {
            power_law("linear", 1, 10),
            power_law("square_root", 0.5, 10),
            power_law("tenth", 0.1, 10),
            power_law("tenth_scaled", 0.1, 10, {.scale = 10}),
            power_law("hundredth", 0.01, 10),
            power_law("cubic", 3, 100),

            expm1("gentle", 100),
            expm1("steep", 40),

            reversed_hyperbola("gentle", 512, 512),
            reversed_hyperbola("near_pole", 256.01, 1),
        });
}

auto append_offset_cases(std::vector<construction_case_t>& cases) -> void
{
    // the cusp lands at 0.6 of the fade's support
    static constexpr auto cusp_sync_speed = scalar_t{0.5};
    static constexpr auto cusp_scale = cusp_sync_speed / (scalar_t{0.6} * fade_t::max_width);

    // last representable step of the domain
    static constexpr auto last_begin = scalar_t{0x1.fffffffffffffp7};

    // onset_fade_integration_test.cpp covers these onsets, some of them in one interpretation only
    append(cases,
        {
            power_law_offset<c1_t>("hard_tenth", 0.1, {.begin = 16, .width = 0}),
            power_law_offset<c1_t>("narrow_quarter", 0.25, {.begin = 0.1, .width = 0.001}),
            power_law_offset<c1_t>("narrow_tenth", 0.1, {.begin = 0.1, .width = 0.001}),
            power_law_offset<c1_t>("wide_tenth", 0.1, {.begin = 1, .width = 1}),
            power_law_offset<c1_t>("wide_twentieth", 0.05, {.begin = 1, .width = 1}),
            power_law_offset<c1_t>("release_without_hold", 0.1, {.begin = 0, .width = 1}),
            synchronous_offset<c1_t>(
                "cusp_inside_fade", {1.5, 1, 1, cusp_sync_speed}, {.begin = 1, .width = 0, .input_scale = cusp_scale}),
            synchronous_offset<c1_t>(
                "nearly_coincident_points", {1.5, 1, 0.5, 0.035}, {.begin = 0.1, .width = 0.1, .input_scale = 0.7}),
            power_law_offset<c1_t>("adjacent_to_domain_end", 1, {.begin = last_begin, .width = 0}),
        });

    // without the fade, which is known to miss tolerance as a gain
    cases.push_back(create_injected_case("offset/hard_tenth_without_fade",
        "PowerLaw unit speed 10, power 0.1; begin 16, C1 width 0, no fade",
        literal_offset<c1_t>(power_law_creator(0.1), {.begin = 16, .width = 0})));

    // NAST has no closed antiderivative, so each evaluation inside the release costs a fixed quadrature
    append(cases,
        {
            power_law_offset<cinfinity_t>("nast_tenth", 0.1, {.begin = 16, .width = 1}),
            power_law_offset<cinfinity_t>("nast_wide_tenth", 0.1, {.begin = 1, .width = 100}),
            power_law_offset<cinfinity_t>("nast_thousandth", 0.001, {.begin = 16, .width = 1}),
            synchronous_offset<cinfinity_t>("nast_synchronous", {1.5, 1, 1, 5}, {.begin = 1, .width = 10}),
        });

    // shaped like the slowest target and the slowest spline of 4000 random offsets
    append(cases,
        {
            synchronous_offset<cinfinity_t>("slow_target", {480, 220, 0.9, 0.0016}, {.begin = 0.1, .width = 190}),
            synchronous_offset<c1_t>("slow_spline", {450, 800, 0.15, 0.002}, {.begin = 53, .width = 0}),
        });

    // every remaining family behind one ordinary offset
    static constexpr auto ordinary = offset_shaping_t{.begin = 2, .width = 1};
    append(cases,
        {
            synchronous_offset<c1_t>("synchronous", {1.5, 1, 0.5, 5}, ordinary),
            offset_case<c1_t>(
                "smooth_gain", "SmoothGain defaults", authored_creator(curves::smooth_gain_config_t{}), ordinary),
            offset_case<c1_t>(
                "log_normal", "LogNormal defaults", authored_creator(curves::log_normal_config_t{}), ordinary),
            offset_case<c1_t>("saturating_ramp", "SaturatingRamp defaults",
                authored_creator(curves::saturating_ramp_config_t{}), ordinary),
            offset_case<c1_t>("expm1", "Expm1 speed scale 100",
                creator<curves::expm1_t<scalar_t>>("expm1_t", {.speed_scale = 100}), ordinary),
            offset_case<c1_t>("reversed_hyperbola", "ReversedHyperbola pole speed 512, numerator 512",
                creator<curves::reversed_hyperbola_t<scalar_t>>(
                    "reversed_hyperbola_t", {.pole_speed = 512, .numerator = 512}),
                ordinary),
        });
}

} // namespace

auto create_construction_corpus() -> std::vector<construction_case_t>
{
    auto cases = std::vector<construction_case_t>{};
    append_registered_cases(cases);
    append_unregistered_cases(cases);
    append_offset_cases(cases);
    return cases;
}

} // namespace crv::performance
