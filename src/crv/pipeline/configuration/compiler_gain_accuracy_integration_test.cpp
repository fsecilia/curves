// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "compiler.hpp"
#include <crv/curves/log_normal/log_normal_config.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp_config.hpp>
#include <crv/curves/smooth_gain/smooth_gain_config.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/config.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/curves.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/test.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <ostream>
#include <string_view>
#include <tuple>
#include <utility>

namespace crv::pipeline::configuration {
namespace {

// compiles one authored profile with the production compiler
struct pipeline_compiler_integration_test_t : Test
{
    using interpretation_t = curves::curve_interpretation_t;
    using synchronous_config_t = curves::synchronous_config_t;
    using log_normal_config_t = curves::log_normal_config_t;
    using smooth_gain_config_t = curves::smooth_gain_config_t;
    using saturating_ramp_config_t = curves::saturating_ramp_config_t;

    model::device_t device;
    model::profile_t profile;
    compiler_t compile;

    pipeline_compiler_integration_test_t() { device.dpi.value(800); }

    // selects a curve and its interpretation, and returns its configuration for further authoring
    template <typename config_t> auto activate(interpretation_t interpretation) -> model::curve_config_t<config_t>&
    {
        static constexpr auto index = tuple::index_v<config_t, model::curve_configs_t>;
        profile.curves.active.value(static_cast<model::curve_id_t>(index));
        auto& config = std::get<index>(profile.curves.configs);
        config.interpretation.value(interpretation);
        return config;
    }
};

// compares the runtime gain spline with the production target that the compiler fitted
//
// Each test compiles an authored profile with the production compiler, rebuilds the target from the same authored
// configuration, and measures the runtime gain against it at off-estimator coordinates: k/8 of each segment for
// k = 1..7, and 1/pi of it. The residual estimator never samples these. Only the spline's error is measured, so the
// target's own accuracy, such as the sensitivity quadrature's, is not tested here.
struct pipeline_compiler_gain_accuracy_test_t : pipeline_compiler_integration_test_t
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = pipeline_t::gain_t;
    using target_gain_t = std::function<scalar_t(scalar_t)>;
    using common_input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<scalar_t>;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using critical_point_builder_t
        = model::construction::critical_point_builder_t<scalar_t, antiderivative_factory_t::default_rule_t>;
    using sensitivity_target_builder_t = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto off_estimator_fractions = std::array{scalar_t{1} / 8, scalar_t{2} / 8, scalar_t{3} / 8,
        scalar_t{4} / 8, scalar_t{5} / 8, scalar_t{6} / 8, scalar_t{7} / 8, std::numbers::inv_pi_v<scalar_t>};

    // leaves room for ordinary production splines, which can slightly exceed the gain tolerance off the estimator
    static constexpr auto ordinary_bound = 5 * spline_policy_t::spline_gain_tolerance;

    // rebuilds the target gain that the compiler fits
    template <typename curve_config_t> static auto build_target_gain(curve_config_t const& config) -> target_gain_t
    {
        auto curve = model::authored_curve_factory_t<scalar_t>{}(config.specific).value();
        auto input_shaped = common_input_builder_t{}(std::move(curve), config.common).value();
        auto const shape_curve
            = common_output_builder_t{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};
        auto shaped = shape_curve(shaping::curve_evaluator_t{std::move(input_shaped)}, config.common, domain_end);
        if (!shaped) return {};

        switch (config.interpretation.value())
        {
            case interpretation_t::gain:
            {
                auto target = target::gain_curve_target_builder_t{}(std::move(*shaped));
                return [target = std::move(target)](scalar_t x) { return target.gain(x); };
            }
            case interpretation_t::sensitivity:
            {
                auto const critical_points = critical_point_builder_t{}(*shaped, domain_end);
                auto const build_target = sensitivity_target_builder_t{
                    .build_antiderivative = antiderivative_factory_t{},
                    .gain_tolerance = spline_policy_t::target_policy_t::sensitivity_gain_tolerance,
                    .first_query = spline_policy_t::target_policy_t::sensitivity_first_query,
                    .depth_limit = spline_policy_t::target_policy_t::sensitivity_depth_limit,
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
    static auto max_spline_error(gain_t const& gain, target_gain_t const& target_gain) -> scalar_t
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

    // compiles the profile once and checks everything that must hold of its runtime gain
    auto expect_accurate_runtime(auto const& curve, scalar_t bound) const -> void
    {
        auto const compiled = compile(device, profile);
        ASSERT_TRUE(compiled);
        auto const& gain = compiled->runtime.gain;

        auto const target_gain = build_target_gain(curve);
        ASSERT_TRUE(target_gain);
        EXPECT_LE(max_spline_error(gain, target_gain), bound);

        // The final tangent is anchored at the runtime gain of the domain end, while its slope comes from the encoded
        // coefficients of the last segment, or is zero where they round below a flat end. These guard that both stay
        // consistent.
        EXPECT_EQ(gain.extend_final_tangent.y0, evaluate(gain, gain.segment_locator.x_max()));
        EXPECT_GE(gain.extend_final_tangent.slope.significand, 0);
    }
};

// Transfer secants beyond the gain format's 1024 with gain inside it. Before delayed alignment, these saturated,
// exhausted the segment budget, and measured errors of about 0.94, 0.10 and 6.2e-3.

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_scale_600)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.common.scale.output.value(600.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, log_normal_scale_500)
{
    auto& curve = activate<log_normal_config_t>(interpretation_t::gain);
    curve.common.scale.output.value(500.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, smooth_gain_elastic_scale_250)
{
    auto& curve = activate<smooth_gain_config_t>(interpretation_t::gain);
    curve.specific.elasticity.value(3.0);
    curve.common.scale.output.value(250.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

// The transfer slope of this profile reaches 99480, and its steepest intervals reach the production width floor. Its
// error is width-limited near x = 5, not range-limited, so the bound only separates it from the former saturated
// error of about 37 without claiming the gain tolerance.
TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_motivity_1000_gamma_1000)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.specific.motivity.value(1000.0);
    curve.specific.gamma.value(1000.0);

    static constexpr auto width_limited_bound = scalar_t{1e-3};
    expect_accurate_runtime(curve, width_limited_bound);
}

// The same high scales are ordinary under sensitivity, whose gain rises gently from the origin.

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_scale_600_sensitivity)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    curve.common.scale.output.value(600.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, log_normal_scale_500_sensitivity)
{
    auto& curve = activate<log_normal_config_t>(interpretation_t::sensitivity);
    curve.common.scale.output.value(500.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

// A transfer slope of about 189, inside the former limit, in both interpretations.

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_motivity_100_gamma_10)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.specific.motivity.value(100.0);
    curve.specific.gamma.value(10.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_motivity_100_gamma_10_sensitivity)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    curve.specific.motivity.value(100.0);
    curve.specific.gamma.value(10.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

// Ordinary profiles: defaults, a fixed anchor with a fractional scale, an offset anchor with a larger scale, a zero
// baseline, and a knot a few doubles below the domain end. Each is a nonzero-origin spline whose values move by at
// most one raw unit under delayed alignment.

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_default)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_default_sensitivity)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_fixed_anchor)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.common.scale.output.value(0.5);
    curve.common.anchor.mode.value(model::anchor_mode_t::fixed);
    curve.common.anchor.height.value(1.5);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_offset_anchor_sensitivity)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    curve.common.scale.output.value(2.0);
    curve.common.anchor.height.value(0.25);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_input_scale)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.common.scale.input.value(0.1);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_input_and_output_scale_offset_anchor_sensitivity)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    curve.common.scale.input.value(10.0);
    curve.common.scale.output.value(2.0);
    curve.common.anchor.height.value(0.25);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, log_normal_baseline_zero)
{
    auto& curve = activate<log_normal_config_t>(interpretation_t::gain);
    curve.specific.baseline.value(0.0);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, smooth_gain_default_sensitivity)
{
    auto& curve = activate<smooth_gain_config_t>(interpretation_t::sensitivity);
    expect_accurate_runtime(curve, ordinary_bound);
}

TEST_F(pipeline_compiler_gain_accuracy_test_t, synchronous_knot_near_domain_end)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    auto sync_speed = domain_end;
    for (auto step = int_t{0}; step < 118; ++step) sync_speed = std::nextafter(sync_speed, scalar_t{0});
    curve.specific.sync_speed.value(sync_speed);
    expect_accurate_runtime(curve, ordinary_bound);
}

// With a sharp knee far past the domain, gain is the constant 1/motivity everywhere. Both interpretations compile the
// same curve, but the end slope is only rounding, and its sign differs between them.
struct pipeline_compiler_flat_synchronous_test_t : pipeline_compiler_gain_accuracy_test_t,
                                                   WithParamInterface<curves::curve_interpretation_t>
{
    // a few output units
    static constexpr auto flat_bound = scalar_t{1e-15};

    model::curve_config_t<synchronous_config_t>& curve = activate<synchronous_config_t>(GetParam());

    pipeline_compiler_flat_synchronous_test_t()
    {
        curve.specific.smooth.value(1.0 / 16);
        curve.specific.sync_speed.value(1000.0);
    }
};

TEST_P(pipeline_compiler_flat_synchronous_test_t, is_accurate)
{
    expect_accurate_runtime(curve, flat_bound);
}

TEST_P(pipeline_compiler_flat_synchronous_test_t, extension_stays_flat)
{
    auto const compiled = compile(device, profile);
    ASSERT_TRUE(compiled);

    auto const far = evaluate(compiled->runtime.gain, max<x_t>());
    EXPECT_NEAR(from_fixed<scalar_t>(far), 1.0 / curve.specific.motivity.value(), flat_bound);
}

INSTANTIATE_TEST_SUITE_P(interpretations, pipeline_compiler_flat_synchronous_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity),
    [](auto const& info) { return info.param == curves::curve_interpretation_t::gain ? "gain" : "sensitivity"; });

// Saturating Ramp has no critical point at its knee. These cover both ends of the sharpness range, where the knee is
// most spread out and most abrupt, and a zero baseline, where gain passes through the origin.

struct saturating_ramp_case_t
{
    std::string_view name;
    curves::saturating_ramp_profile_t profile;
    float_t baseline;
    float_t sharpness;

    friend auto operator<<(std::ostream& out, saturating_ramp_case_t const& src) -> std::ostream&
    {
        return out << src.name;
    }
};

struct pipeline_compiler_saturating_ramp_accuracy_test_t : pipeline_compiler_gain_accuracy_test_t,
                                                           WithParamInterface<saturating_ramp_case_t>
{
    auto expect_accurate_runtime(interpretation_t interpretation) -> void
    {
        auto& curve = activate<saturating_ramp_config_t>(interpretation);
        curve.specific.profile.value(GetParam().profile);
        curve.specific.baseline.value(GetParam().baseline);
        curve.specific.sharpness.value(GetParam().sharpness);
        pipeline_compiler_gain_accuracy_test_t::expect_accurate_runtime(curve, ordinary_bound);
    }
};

TEST_P(pipeline_compiler_saturating_ramp_accuracy_test_t, gain)
{
    expect_accurate_runtime(interpretation_t::gain);
}

TEST_P(pipeline_compiler_saturating_ramp_accuracy_test_t, sensitivity)
{
    expect_accurate_runtime(interpretation_t::sensitivity);
}

saturating_ramp_case_t const saturating_ramp_cases[] = {
    {"arctan_least_sharp", curves::saturating_ramp_profile_t::arctan, 1.0, 0.125},
    {"arctan_sharpest", curves::saturating_ramp_profile_t::arctan, 1.0, 16.0},
    {"tanh_least_sharp", curves::saturating_ramp_profile_t::tanh, 1.0, 0.125},
    {"tanh_sharpest", curves::saturating_ramp_profile_t::tanh, 1.0, 16.0},
    {"exponential_least_sharp", curves::saturating_ramp_profile_t::exponential, 1.0, 0.125},
    {"exponential_unit_sharpness", curves::saturating_ramp_profile_t::exponential, 1.0, 1.0},
    {"exponential_sharpest", curves::saturating_ramp_profile_t::exponential, 1.0, 16.0},
    {"arctan_through_origin", curves::saturating_ramp_profile_t::arctan, 0.0, 1.0},
    {"tanh_through_origin", curves::saturating_ramp_profile_t::tanh, 0.0, 1.0},
    {"exponential_through_origin", curves::saturating_ramp_profile_t::exponential, 0.0, 1.0},
};
INSTANTIATE_TEST_SUITE_P(saturating_ramp, pipeline_compiler_saturating_ramp_accuracy_test_t,
    ValuesIn(saturating_ramp_cases), test_name_generator_t<saturating_ramp_case_t>{});

// Authored profiles that keep changing near the origin, in both interpretations.
//
// The first group changes over many octaves, down to the origin or most of the way there. Its gain is far from its
// value at 0 until x is tiny, so it needs segments much narrower than 2^-16 there. The second group places its whole
// transition below about 0.01.
struct pipeline_compiler_near_origin_accuracy_test_t : pipeline_compiler_gain_accuracy_test_t,
                                                       WithParamInterface<curves::curve_interpretation_t>
{
    // Production splines can slightly exceed the gain tolerance off the estimator.
    static constexpr auto near_origin_bound = scalar_t{1.25} * spline_policy_t::spline_gain_tolerance;

    // requires every segment to meet the tolerance on the estimator, and the runtime gain to stay near it elsewhere
    auto expect_resolved_runtime(auto const& curve) const -> void
    {
        auto const compiled = compile(device, profile);
        ASSERT_TRUE(compiled);
        EXPECT_EQ(compiled->quality.spline.counts.above_effective_tolerance(), 0);

        auto const target_gain = build_target_gain(curve);
        ASSERT_TRUE(target_gain);
        EXPECT_LE(max_spline_error(compiled->runtime.gain, target_gain), near_origin_bound);

        // The gain at rest is the curve's own value at 0, not one taken from a nearby coordinate. The runtime and
        // to_fixed round ties differently, so this compares the values within half an output unit.
        auto const gain_at_rest = from_fixed<scalar_t>(evaluate(compiled->runtime.gain, x_t{0}));
        EXPECT_LE(std::abs(gain_at_rest - target_gain(0)), from_fixed<scalar_t>(gain_t::y_t::literal(1)) / 2);
    }
};

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, synchronous_motivity_1000)
{
    auto& curve = activate<synchronous_config_t>(GetParam());
    curve.specific.motivity.value(1000.0);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, synchronous_gamma_0_001)
{
    auto& curve = activate<synchronous_config_t>(GetParam());
    curve.specific.gamma.value(0.001);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, synchronous_smooth_1)
{
    auto& curve = activate<synchronous_config_t>(GetParam());
    curve.specific.smooth.value(1.0);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, smooth_gain_wide_transition)
{
    auto& curve = activate<smooth_gain_config_t>(GetParam());
    curve.specific.g_t.value(0.2);
    curve.specific.g_f.value(5.0);
    curve.specific.v_50.value(0.5);
    curve.specific.elasticity.value(0.5);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, saturating_ramp_steep_and_least_sharp)
{
    auto& curve = activate<saturating_ramp_config_t>(GetParam());
    curve.specific.slope.value(1000.0);
    curve.specific.sharpness.value(0.125);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, synchronous_sync_speed_0_001)
{
    auto& curve = activate<synchronous_config_t>(GetParam());
    curve.specific.sync_speed.value(0.001);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, log_normal_peak_0_01)
{
    auto& curve = activate<log_normal_config_t>(GetParam());
    curve.specific.accel_peak.value(0.01);
    curve.specific.max_accel.value(20.0);
    expect_resolved_runtime(curve);
}

TEST_P(pipeline_compiler_near_origin_accuracy_test_t, smooth_gain_midpoint_0_001)
{
    auto& curve = activate<smooth_gain_config_t>(GetParam());
    curve.specific.v_50.value(0.001);
    expect_resolved_runtime(curve);
}

INSTANTIATE_TEST_SUITE_P(interpretations, pipeline_compiler_near_origin_accuracy_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// checks the exact anchor at every nonzero segment origin of a near-origin profile
//
// Delayed alignment recovers the stored gain anchor exactly at u = 0, however small the origin. These profiles place
// their features below about 0.01, so their segments start at tiny raw origins. The fixture above checks their
// accuracy.
struct pipeline_compiler_near_origin_test_t : pipeline_compiler_integration_test_t
{
    using gain_t = pipeline_t::gain_t;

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

    auto expect_exact_anchors() const -> void
    {
        auto const compiled = compile(device, profile);
        ASSERT_TRUE(compiled);
        EXPECT_EQ(inexact_anchor_count(compiled->runtime.gain), 0);
    }
};

TEST_F(pipeline_compiler_near_origin_test_t, synchronous_sync_speed_0_001)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::gain);
    curve.specific.sync_speed.value(0.001);
    expect_exact_anchors();
}

TEST_F(pipeline_compiler_near_origin_test_t, log_normal_peak_0_01)
{
    auto& curve = activate<log_normal_config_t>(interpretation_t::gain);
    curve.specific.accel_peak.value(0.01);
    curve.specific.max_accel.value(20.0);
    expect_exact_anchors();
}

TEST_F(pipeline_compiler_near_origin_test_t, smooth_gain_midpoint_0_001)
{
    auto& curve = activate<smooth_gain_config_t>(interpretation_t::gain);
    curve.specific.v_50.value(0.001);
    expect_exact_anchors();
}

TEST_F(pipeline_compiler_near_origin_test_t, smooth_gain_midpoint_0_001_sensitivity)
{
    auto& curve = activate<smooth_gain_config_t>(interpretation_t::sensitivity);
    curve.specific.v_50.value(0.001);
    expect_exact_anchors();
}

// The extreme Synchronous profile compiles under sensitivity with every published segment admitted by the runtime
// validator. This checks runtime admission only, not the accuracy of either the quadrature or the spline.
TEST_F(pipeline_compiler_integration_test_t, synchronous_motivity_1000_gamma_1000_sensitivity_compiles)
{
    auto& curve = activate<synchronous_config_t>(interpretation_t::sensitivity);
    curve.specific.motivity.value(1000.0);
    curve.specific.gamma.value(1000.0);

    EXPECT_TRUE(compile(device, profile));
}

} // namespace
} // namespace crv::pipeline::configuration
