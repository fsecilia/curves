// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "compiler.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/config.hpp>
#include <crv/model/curves/curves.hpp>
#include <crv/model/curves/synchronous.hpp>
#include <crv/model/shaping/construction/common_output_builder.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/test/test.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>
#include <utility>

namespace crv::pipeline::configuration {
namespace {

using interpretation_t = model::curve_interpretation_t;
using curve_id_t = model::curves::curve_id_t;

// one registered profile and the largest spline error it must meet
struct gain_accuracy_case_t
{
    char const* name;
    curve_id_t curve;
    interpretation_t interpretation;
    auto (*configure)(model::profile_t& profile) -> void;
    float_t max_spline_error;
};

// compares the runtime gain spline with the production target that the compiler fitted
//
// Each case compiles a registered profile with the production compiler, rebuilds the target from the same authored
// configuration, and measures the runtime gain against it at off-estimator coordinates: k/8 of each segment for
// k = 1..7, and 1/pi of it. The residual estimator never samples these. Only the spline's error is measured, so the
// target's own accuracy, such as the sensitivity quadrature's, is not tested here.
struct pipeline_compiler_gain_accuracy_test_t : TestWithParam<gain_accuracy_case_t>
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = pipeline_t::gain_t;
    using target_gain_t = std::function<scalar_t(scalar_t)>;
    using common_output_builder_t = shaping::construction::common_output_builder_t<scalar_t>;
    using critical_point_builder_t = construction::critical_point_builder_t<scalar_t, x_t>;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using sensitivity_target_builder_t = spline::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto off_estimator_fractions = std::array{scalar_t{1} / 8, scalar_t{2} / 8, scalar_t{3} / 8,
        scalar_t{4} / 8, scalar_t{5} / 8, scalar_t{6} / 8, scalar_t{7} / 8, std::numbers::inv_pi_v<scalar_t>};

    model::device_t device;
    model::profile_t profile;
    compiler_t compile;

    pipeline_compiler_gain_accuracy_test_t()
    {
        device.dpi.value(800);
        profile.curves.active.value(GetParam().curve);
        tuple::visit_at(profile.curves.configs, active_index(),
            [&](auto& config) { config.interpretation.value(GetParam().interpretation); });
        GetParam().configure(profile);
    }

    auto active_index() const -> std::size_t { return static_cast<std::size_t>(profile.curves.active.value()); }

    // rebuilds the target gain that the compiler fits for the active curve
    auto build_target_gain() const -> target_gain_t
    {
        auto result = target_gain_t{};
        tuple::visit_at(
            profile.curves.configs, active_index(), [&](auto const& config) { result = build_target_gain(config); });
        return result;
    }

    template <typename curve_config_t> auto build_target_gain(curve_config_t const& config) const -> target_gain_t
    {
        using curve_t = curve_config_t::specific_curve_config_t::curve_t;
        using evaluator_t = curve_t::template evaluator_t<scalar_t>;

        auto const shape_curve
            = common_output_builder_t{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};
        auto shaped
            = shape_curve(shaping::curve_evaluator_t{evaluator_t{model::curves::to_params<scalar_t>(config.specific)}},
                config.common, domain_end);
        if (!shaped) return {};

        switch (config.interpretation.value())
        {
            case interpretation_t::gain:
            {
                auto target = spline::gain_curve_target_builder_t{}(std::move(*shaped));
                return [target = std::move(target)](scalar_t x) { return target.gain(x); };
            }
            case interpretation_t::sensitivity:
            {
                auto const critical_points = critical_point_builder_t{}(*shaped, domain_end);
                auto const build_target = sensitivity_target_builder_t{
                    .build_antiderivative = antiderivative_factory_t{},
                    .gain_tolerance = spline_policy_t::sensitivity_gain_tolerance,
                    .first_query = spline_policy_t::sensitivity_first_query,
                    .depth_limit = spline_policy_t::sensitivity_depth_limit,
                };
                auto built = build_target(std::move(*shaped), domain_end, critical_points.integration);
                return [target = std::move(built.target)](scalar_t x) { return target.gain(x); };
            }
        }
        std::unreachable();
    }

    static auto evaluate(gain_t const& gain, x_t x) -> gain_t::y_t
    {
        auto hint = gain_t::hint_t{};
        return gain.evaluate(x, hint);
    }

    // returns the largest difference between runtime and target gain at off-estimator coordinates and the domain end
    auto max_spline_error(gain_t const& gain, target_gain_t const& target_gain) const -> scalar_t
    {
        auto const& locator = gain.segment_locator;
        auto hint = gain_t::hint_t{};
        auto const end = locator.x_max();
        auto result = std::abs(from_fixed<scalar_t>(evaluate(gain, end)) - target_gain(from_fixed<scalar_t>(end)));
        for (auto segment = int_t{0}; segment < locator.segment_count(); ++segment)
        {
            auto const origin = locator.segment_origin(segment);
            auto const width = static_cast<scalar_t>((locator.segment_end(segment) - origin).value);
            for (auto const fraction : off_estimator_fractions)
            {
                auto const x = origin + x_t::literal(static_cast<int64_t>(width * fraction));
                auto const runtime = from_fixed<scalar_t>(gain.evaluate(x, hint));
                result = std::max(result, std::abs(runtime - target_gain(from_fixed<scalar_t>(x))));
            }
        }
        return result;
    }
};

// a few output units of the gain tolerance: ordinary production splines measure up to about 2.1e-6 off the estimator
constexpr auto ordinary_bound = float_t{1e-5};

// The transfer slope of this profile reaches 99480, and its steepest intervals reach the production width floor. Its
// error is width-limited near x = 5, not range-limited, so the bound only separates it from the former saturated
// error of about 37 without claiming the gain tolerance.
constexpr auto width_limited_bound = float_t{1e-3};

auto synchronous(model::profile_t& profile) -> model::curves::synchronous_t::config_t&
{
    return std::get<0>(profile.curves.configs).specific;
}

gain_accuracy_case_t const gain_accuracy_cases[] = {
    // Transfer secants beyond the gain format's 1024 with gain inside it. Before delayed alignment, these saturated,
    // exhausted the segment budget, and measured errors of about 0.94, 0.10 and 6.2e-3.
    {"synchronous_scale_600", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) { std::get<0>(profile.curves.configs).common.scale.output.value(600.0); },
        ordinary_bound},
    {"log_normal_scale_500", curve_id_t::log_normal, interpretation_t::gain,
        [](model::profile_t& profile) { std::get<1>(profile.curves.configs).common.scale.output.value(500.0); },
        ordinary_bound},
    {"smooth_gain_elastic_scale_250", curve_id_t::smooth_gain, interpretation_t::gain,
        [](model::profile_t& profile) {
            auto& config = std::get<2>(profile.curves.configs);
            config.specific.elasticity.value(3.0);
            config.common.scale.output.value(250.0);
        },
        ordinary_bound},
    {"synchronous_motivity_1000_gamma_1000", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) {
            synchronous(profile).motivity.value(1000.0);
            synchronous(profile).gamma.value(1000.0);
        },
        width_limited_bound},

    // The same high scales are ordinary under sensitivity, whose gain rises gently from the origin.
    {"synchronous_scale_600_sensitivity", curve_id_t::synchronous, interpretation_t::sensitivity,
        [](model::profile_t& profile) { std::get<0>(profile.curves.configs).common.scale.output.value(600.0); },
        ordinary_bound},
    {"log_normal_scale_500_sensitivity", curve_id_t::log_normal, interpretation_t::sensitivity,
        [](model::profile_t& profile) { std::get<1>(profile.curves.configs).common.scale.output.value(500.0); },
        ordinary_bound},

    // A transfer slope of about 189, inside the former limit, in both interpretations.
    {"synchronous_motivity_100_gamma_10", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) {
            synchronous(profile).motivity.value(100.0);
            synchronous(profile).gamma.value(10.0);
        },
        ordinary_bound},
    {"synchronous_motivity_100_gamma_10_sensitivity", curve_id_t::synchronous, interpretation_t::sensitivity,
        [](model::profile_t& profile) {
            synchronous(profile).motivity.value(100.0);
            synchronous(profile).gamma.value(10.0);
        },
        ordinary_bound},

    // Ordinary profiles: defaults, a fixed anchor with a fractional scale, an offset anchor with a larger scale, a zero
    // baseline, and a knot a few doubles below the domain end. Each is a nonzero-origin spline whose values move by at
    // most one raw unit under delayed alignment.
    {"synchronous_default", curve_id_t::synchronous, interpretation_t::gain, [](model::profile_t&) {}, ordinary_bound},
    {"synchronous_default_sensitivity", curve_id_t::synchronous, interpretation_t::sensitivity,
        [](model::profile_t&) {}, ordinary_bound},
    {"synchronous_fixed_anchor", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) {
            auto& common = std::get<0>(profile.curves.configs).common;
            common.scale.output.value(0.5);
            common.anchor.mode.value(model::anchor_mode_t::fixed);
            common.anchor.height.value(1.5);
        },
        ordinary_bound},
    {"synchronous_offset_anchor_sensitivity", curve_id_t::synchronous, interpretation_t::sensitivity,
        [](model::profile_t& profile) {
            auto& common = std::get<0>(profile.curves.configs).common;
            common.scale.output.value(2.0);
            common.anchor.height.value(0.25);
        },
        ordinary_bound},
    {"log_normal_baseline_zero", curve_id_t::log_normal, interpretation_t::gain,
        [](model::profile_t& profile) { std::get<1>(profile.curves.configs).specific.baseline.value(0.0); },
        ordinary_bound},
    {"smooth_gain_default_sensitivity", curve_id_t::smooth_gain, interpretation_t::sensitivity,
        [](model::profile_t&) {}, ordinary_bound},
    {"synchronous_knot_near_domain_end", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) {
            auto sync_speed = float_t{pipeline_compiler_gain_accuracy_test_t::domain_end};
            for (auto step = int_t{0}; step < 118; ++step) sync_speed = std::nextafter(sync_speed, float_t{0});
            synchronous(profile).sync_speed.value(sync_speed);
        },
        ordinary_bound},
};

TEST_P(pipeline_compiler_gain_accuracy_test_t, runtime_spline_meets_its_bound_off_the_estimator)
{
    auto const compiled = compile(device, profile);
    ASSERT_TRUE(compiled);
    auto const target_gain = build_target_gain();
    ASSERT_TRUE(target_gain);
    EXPECT_LE(max_spline_error(compiled->runtime.gain, target_gain), GetParam().max_spline_error);
}

// The final tangent is anchored at the runtime gain of the domain end, while its slope comes from the encoded
// coefficients of the last segment. These guard that both stay consistent for every profile above.
TEST_P(pipeline_compiler_gain_accuracy_test_t, final_tangent_starts_at_runtime_endpoint_gain)
{
    auto const compiled = compile(device, profile);
    ASSERT_TRUE(compiled);
    auto const& gain = compiled->runtime.gain;
    EXPECT_EQ(gain.extend_final_tangent.y0, evaluate(gain, gain.segment_locator.x_max()));
}

TEST_P(pipeline_compiler_gain_accuracy_test_t, final_extrapolation_slope_is_nonnegative)
{
    auto const compiled = compile(device, profile);
    ASSERT_TRUE(compiled);
    EXPECT_GE(compiled->runtime.gain.extend_final_tangent.slope.significand, 0);
}

INSTANTIATE_TEST_SUITE_P(profiles, pipeline_compiler_gain_accuracy_test_t, ValuesIn(gain_accuracy_cases),
    test_name_generator_t<gain_accuracy_case_t>{});

// near-origin profile whose anchors must be exact at every nonzero segment origin
struct near_origin_case_t
{
    char const* name;
    curve_id_t curve;
    interpretation_t interpretation;
    auto (*configure)(model::profile_t& profile) -> void;
};

// checks the exact anchor at every nonzero segment origin of a near-origin profile
//
// Delayed alignment recovers the stored gain anchor exactly at u = 0, however small the origin. These profiles place
// their features below about 0.01, so their segments start at tiny raw origins. Their accuracy is not asserted: each
// stays above tolerance at the production width floor (D3), which delayed alignment does not change.
struct pipeline_compiler_near_origin_test_t : TestWithParam<near_origin_case_t>
{
    using gain_t = pipeline_t::gain_t;

    model::device_t device;
    model::profile_t profile;
    compiler_t compile;

    pipeline_compiler_near_origin_test_t()
    {
        device.dpi.value(800);
        profile.curves.active.value(GetParam().curve);
        tuple::visit_at(profile.curves.configs, static_cast<std::size_t>(GetParam().curve),
            [&](auto& config) { config.interpretation.value(GetParam().interpretation); });
        GetParam().configure(profile);
    }

    // counts nonzero segment origins whose runtime gain differs from the stored anchor
    static auto inexact_anchor_count(gain_t const& gain) -> int_t
    {
        auto const& locator = gain.segment_locator;
        auto hint = gain_t::hint_t{};
        auto result = int_t{0};
        for (auto segment = int_t{0}; segment < locator.segment_count(); ++segment)
        {
            auto const origin = locator.segment_origin(segment);
            if (origin == gain_t::x_t{0}) continue;
            auto const anchor = gain.segments[static_cast<std::size_t>(segment)].unpacked_segment().g0;
            if (gain.evaluate(origin, hint) != anchor) ++result;
        }
        return result;
    }
};

near_origin_case_t const near_origin_cases[] = {
    {"synchronous_sync_speed_0_001", curve_id_t::synchronous, interpretation_t::gain,
        [](model::profile_t& profile) { synchronous(profile).sync_speed.value(0.001); }},
    {"log_normal_peak_0_01", curve_id_t::log_normal, interpretation_t::gain,
        [](model::profile_t& profile) {
            auto& specific = std::get<1>(profile.curves.configs).specific;
            specific.accel_peak.value(0.01);
            specific.max_accel.value(20.0);
        }},
    {"smooth_gain_midpoint_0_001", curve_id_t::smooth_gain, interpretation_t::gain,
        [](model::profile_t& profile) { std::get<2>(profile.curves.configs).specific.v_50.value(0.001); }},
    {"smooth_gain_midpoint_0_001_sensitivity", curve_id_t::smooth_gain, interpretation_t::sensitivity,
        [](model::profile_t& profile) { std::get<2>(profile.curves.configs).specific.v_50.value(0.001); }},
};

TEST_P(pipeline_compiler_near_origin_test_t, runtime_recovers_every_anchor_exactly)
{
    auto const compiled = compile(device, profile);
    ASSERT_TRUE(compiled);
    EXPECT_EQ(inexact_anchor_count(compiled->runtime.gain), 0);
}

INSTANTIATE_TEST_SUITE_P(profiles, pipeline_compiler_near_origin_test_t, ValuesIn(near_origin_cases),
    test_name_generator_t<near_origin_case_t>{});

// The extreme Synchronous profile compiles under sensitivity with every published segment admitted by the runtime
// validator. This checks runtime admission only, not the accuracy of either the quadrature or the spline.
struct pipeline_compiler_extreme_sensitivity_test_t : Test
{
    model::device_t device;
    model::profile_t profile;
    compiler_t compile;

    pipeline_compiler_extreme_sensitivity_test_t()
    {
        device.dpi.value(800);
        auto& config = std::get<0>(profile.curves.configs);
        config.interpretation.value(interpretation_t::sensitivity);
        config.specific.motivity.value(1000.0);
        config.specific.gamma.value(1000.0);
    }
};

TEST_F(pipeline_compiler_extreme_sensitivity_test_t, motivity_1000_gamma_1000_compiles)
{
    EXPECT_TRUE(compile(device, profile));
}

} // namespace
} // namespace crv::pipeline::configuration
