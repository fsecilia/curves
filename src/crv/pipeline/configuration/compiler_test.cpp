// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "compiler.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/continuity.hpp>
#include <crv/tuple.hpp>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration {
namespace {

constexpr auto supported_curve_ids = [] {
    auto result = std::array<model::curve_id_t, static_cast<std::size_t>(model::curves_count)>{};
    for (auto index = std::size_t{}; index < result.size(); ++index)
    {
        result[index] = static_cast<model::curve_id_t>(index);
    }
    return result;
}();

struct pipeline_compiler_curve_test_t : TestWithParam<model::curve_id_t>
{
    model::device_t device;
    model::profile_t profile;
    compiler_t sut;

    pipeline_compiler_curve_test_t()
    {
        device.dpi.value(800);
        profile.curves.active.value(GetParam());
    }
};

TEST_P(pipeline_compiler_curve_test_t, supported_authored_curve_compiles_to_valid_runtime)
{
    EXPECT_TRUE(sut(device, profile));
}
INSTANTIATE_TEST_SUITE_P(supported_curves, pipeline_compiler_curve_test_t, ValuesIn(supported_curve_ids));

struct pipeline_compiler_test_t : Test
{
    static constexpr auto gain_tolerance
        = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>::spline_gain_tolerance;

    model::device_t device;
    model::profile_t profile;
    compiler_t sut;

    pipeline_compiler_test_t() { device.dpi.value(800); }

    [[nodiscard]] static auto gain_at(compiler_t::product_t const& compiled, float_t input) -> float_t
    {
        auto hint = pipeline_t::gain_t::hint_t{};
        auto const x = to_fixed<pipeline_t::gain_t::x_t>(input);
        return from_fixed<float_t>(compiled.runtime.gain.evaluate(x, hint));
    }
};

TEST_F(pipeline_compiler_test_t, disabled_filter_reaches_runtime_zero)
{
    profile.filter_halflife.value(0.0);
    auto const result = sut(device, profile);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->runtime.config.half_life, pipeline_t::duration_t{});
}

TEST_F(pipeline_compiler_test_t, output_dpi_reaches_runtime_scale)
{
    device.dpi.value(26'000);
    profile.output_dpi.value(1000);

    auto const result = sut(device, profile);

    EXPECT_TRUE(result
        && result->runtime.config.output_transform.output_scale == pipeline_t::output_scale_t::literal(82'595'525));
}

TEST_F(pipeline_compiler_test_t, high_anisotropy_rotated_transform_is_accepted_end_to_end)
{
    device.rotation.value(45.0);
    profile.anisotropy.value(1000.0);
    EXPECT_TRUE(sut(device, profile));
}

TEST_F(pipeline_compiler_test_t, zero_dpi_fails_before_numerical_construction)
{
    device.dpi.value(0);
    auto const result = sut(device, profile);
    ASSERT_FALSE(result);
    EXPECT_EQ(std::get<construction::authored_validation_result_t>(result.error()).error,
        construction::authored_validation_error_t::dpi);
}

// scaling the input moves the gain at 2v to v, and the mean of a sensitivity up to 2v to the mean up to v
TEST_F(pipeline_compiler_test_t, common_input_scale_reaches_runtime_gain)
{
    auto const baseline = sut(device, profile);
    ASSERT_TRUE(baseline);

    std::get<0>(profile.curves.configs).common.scale.input.value(2.0);
    auto const scaled = sut(device, profile);
    ASSERT_TRUE(scaled);

    EXPECT_NEAR(gain_at(*scaled, 4.0), gain_at(*baseline, 8.0), 2 * gain_tolerance);
}

TEST_F(pipeline_compiler_test_t, common_output_scale_reaches_runtime_gain)
{
    auto const baseline = sut(device, profile);
    ASSERT_TRUE(baseline);

    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.common.scale.output.value(2.0);
    auto const scaled = sut(device, profile);
    ASSERT_TRUE(scaled);

    EXPECT_NEAR(gain_at(*scaled, 0.0), 2.0 * gain_at(*baseline, 0.0), gain_tolerance);
}

TEST_F(pipeline_compiler_test_t, relative_positioning_is_applied_after_common_output_scale)
{
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.common.scale.output.value(2.0);
    synchronous.common.anchor.height.value(0.5);

    auto const result = sut(device, profile);
    ASSERT_TRUE(result);

    auto const raw_origin = 1.0 / synchronous.specific.motivity.value();
    EXPECT_NEAR(gain_at(*result, 0.0), 2.0 * raw_origin + 0.5, gain_tolerance);
}

TEST_F(pipeline_compiler_test_t, fixed_anchor_is_unchanged_by_common_output_scale)
{
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.common.anchor.mode.value(model::anchor_mode_t::fixed);
    synchronous.common.anchor.height.value(1.25);

    synchronous.common.scale.output.value(2.0);
    auto const scale_two = sut(device, profile);
    ASSERT_TRUE(scale_two);

    synchronous.common.scale.output.value(4.0);
    auto const scale_four = sut(device, profile);
    ASSERT_TRUE(scale_four);

    EXPECT_NEAR(gain_at(*scale_two, 0.0), 1.25, gain_tolerance);
    EXPECT_NEAR(gain_at(*scale_four, 0.0), 1.25, gain_tolerance);
}

// This floor rounds slightly below the origin value, so anchoring the curve at zero makes the floor slightly negative.
TEST_F(pipeline_compiler_test_t, zero_anchor_accepts_floor_that_rounds_below_origin)
{
    auto& synchronous = std::get<0>(profile.curves.configs);
    synchronous.specific.motivity.value(2.5);
    synchronous.specific.gamma.value(2.0);
    synchronous.common.anchor.mode.value(model::anchor_mode_t::fixed);
    synchronous.common.anchor.height.value(0.0);

    EXPECT_TRUE(sut(device, profile));
}

TEST_F(pipeline_compiler_test_t, smooth_gain_compiles_with_gain_semantics)
{
    profile.curves.active.value(model::curve_id_t::smooth_gain);

    auto const result = sut(device, profile);
    ASSERT_TRUE(result);

    auto const& smooth_gain = std::get<2>(profile.curves.configs).specific;
    EXPECT_NEAR(gain_at(*result, smooth_gain.v_50.value()), 1.0, gain_tolerance);
}

TEST_F(pipeline_compiler_test_t, runtime_spline_keeps_quantized_critical_point_as_knot)
{
    auto const result = sut(device, profile);
    ASSERT_TRUE(result);

    // synchronous reports a critical point at its sync speed
    auto const& synchronous = std::get<0>(profile.curves.configs).specific;
    auto const sync_speed = to_fixed<typename decltype(result->runtime.gain)::x_t>(synchronous.sync_speed.value());
    EXPECT_EQ(result->runtime.gain.segment_locator.locate(sync_speed).origin, sync_speed);
}

// continuity only takes effect once an offset has geometry
struct pipeline_compiler_neutral_offset_test_t
    : pipeline_compiler_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, transitions::continuity_t>>
{
    // for a type without an equality operator; rejects padding, because it is uninitialized
    template <typename value_t>
        requires std::has_unique_object_representations_v<value_t>
    static auto bytes(value_t const& value) -> std::vector<std::byte>
    {
        auto const source = std::as_bytes(std::span{&value, std::size_t{1}});
        return {source.begin(), source.end()};
    }

    pipeline_compiler_neutral_offset_test_t() { profile.curves.active.value(std::get<0>(GetParam())); }

    auto author_continuity() -> void
    {
        tuple::visit_at(profile.curves.configs, static_cast<std::size_t>(std::get<0>(GetParam())),
            [](auto& config) { config.common.offset.continuity.value(std::get<1>(GetParam())); });
    }
};

TEST_P(pipeline_compiler_neutral_offset_test_t, continuity_leaves_packed_runtime_unchanged)
{
    auto const expected = sut(device, profile);
    ASSERT_TRUE(expected);

    author_continuity();
    auto const actual = sut(device, profile);
    ASSERT_TRUE(actual);

    EXPECT_EQ(bytes(actual->runtime.config), bytes(expected->runtime.config));
    EXPECT_EQ(actual->runtime.gain, expected->runtime.gain);
}

INSTANTIATE_TEST_SUITE_P(continuities, pipeline_compiler_neutral_offset_test_t,
    Combine(ValuesIn(supported_curve_ids),
        Values(transitions::continuity_t::c1, transitions::continuity_t::c3, transitions::continuity_t::cinfinity)));

struct pipeline_compiler_quality_test_t : pipeline_compiler_test_t, WithParamInterface<curves::curve_interpretation_t>
{
    pipeline_compiler_quality_test_t()
    {
        std::get<0>(profile.curves.configs).interpretation.value(GetParam());
        std::get<2>(profile.curves.configs).interpretation.value(GetParam());
    }

    // puts the whole transition of SmoothGain near the origin
    auto author_near_origin_curve() -> void
    {
        profile.curves.active.value(model::curve_id_t::smooth_gain);
        std::get<2>(profile.curves.configs).specific.v_50.value(0.001);
    }

    // makes the near-origin transition much narrower than the minimum width
    auto author_limited_curve() -> void
    {
        author_near_origin_curve();
        std::get<2>(profile.curves.configs).specific.elasticity.value(1000.0);
    }
};

TEST_P(pipeline_compiler_quality_test_t, converged_curve_has_only_segments_within_requested_tolerance)
{
    auto const result = sut(device, profile);

    ASSERT_TRUE(result);
    EXPECT_EQ(result->quality.spline.counts,
        (spline::interval_outcome_counts_t{
            .meets_requested_tolerance = result->runtime.gain.segment_locator.segment_count()}));
}

// This transition is resolved only by segments narrower than 2^-10, the earlier minimum width.
TEST_P(pipeline_compiler_quality_test_t, near_origin_curve_has_only_segments_within_requested_tolerance)
{
    author_near_origin_curve();

    auto const result = sut(device, profile);

    ASSERT_TRUE(result);
    EXPECT_EQ(result->quality.spline.counts,
        (spline::interval_outcome_counts_t{
            .meets_requested_tolerance = result->runtime.gain.segment_locator.segment_count()}));
}

TEST_P(pipeline_compiler_quality_test_t, limited_curve_compiles_and_reports_excess)
{
    author_limited_curve();

    auto const result = sut(device, profile);

    ASSERT_TRUE(result);
    auto const& quality = result->quality.spline;
    EXPECT_EQ(quality.counts.total(), result->runtime.gain.segment_locator.segment_count());
    EXPECT_GT(quality.counts.children_below_min_width, 0);
    EXPECT_EQ(quality.counts.above_effective_tolerance(), quality.counts.children_below_min_width);
    ASSERT_TRUE(quality.excess);
    EXPECT_GT(quality.excess->worst.metric_error, quality.excess->worst.effective_tolerance);
}

INSTANTIATE_TEST_SUITE_P(interpretations, pipeline_compiler_quality_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// Valid sensitivity curves whose integration once failed or never finished. Their spline accuracy is not asserted.
struct difficult_sensitivity_case_t
{
    char const* name;
    void (*author)(model::curves_t& curves); // selects and configures a curve
};

struct pipeline_compiler_difficult_sensitivity_test_t : pipeline_compiler_test_t,
                                                        WithParamInterface<difficult_sensitivity_case_t>
{
    using synchronous_config_t = curves::synchronous_config_t;
    using smooth_gain_config_t = curves::smooth_gain_config_t;

    // selects a curve as a sensitivity, and returns its configuration for further authoring
    template <typename config_t> static auto activate(model::curves_t& curves) -> model::curve_config_t<config_t>&
    {
        static constexpr auto index = tuple::index_v<config_t, model::curve_configs_t>;
        curves.active.value(static_cast<model::curve_id_t>(index));
        auto& result = std::get<index>(curves.configs);
        result.interpretation.value(curves::curve_interpretation_t::sensitivity);
        return result;
    }
};

TEST_P(pipeline_compiler_difficult_sensitivity_test_t, compiles)
{
    GetParam().author(profile.curves);
    EXPECT_TRUE(sut(device, profile));
}

// rounding on this transition exceeds the integration tolerance, which refinement cannot fix
auto steep_transition_cases() -> std::vector<difficult_sensitivity_case_t>
{
    using fixture_t = pipeline_compiler_difficult_sensitivity_test_t;
    return {
        {"synchronous",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::synchronous_config_t>(curves);
                curve.common.scale.output.value(3.0);
                curve.specific.motivity.value(1000.0);
                curve.specific.gamma.value(1000.0);
                curve.specific.smooth.value(0.0625);
                curve.specific.sync_speed.value(200.0);
            }},
    };
}
INSTANTIATE_TEST_SUITE_P(steep_transition, pipeline_compiler_difficult_sensitivity_test_t,
    ValuesIn(steep_transition_cases()), test_name_generator_t<difficult_sensitivity_case_t>{});

// these approach the origin too slowly for refinement there to meet a tolerance proportional to width
auto slow_origin_cases() -> std::vector<difficult_sensitivity_case_t>
{
    using fixture_t = pipeline_compiler_difficult_sensitivity_test_t;
    return {
        {"synchronous_large_motivity",
            [](model::curves_t& curves) {
                fixture_t::activate<fixture_t::synchronous_config_t>(curves).specific.motivity.value(1000.0);
            }},
        {"synchronous_small_gamma",
            [](model::curves_t& curves) {
                fixture_t::activate<fixture_t::synchronous_config_t>(curves).specific.gamma.value(0.001);
            }},
        {"synchronous_large_smooth",
            [](model::curves_t& curves) {
                fixture_t::activate<fixture_t::synchronous_config_t>(curves).specific.smooth.value(1.0);
            }},
        {"smooth_gain_low_elasticity",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::smooth_gain_config_t>(curves);
                curve.specific.g_t.value(0.2);
                curve.specific.g_f.value(5.0);
                curve.specific.v_50.value(0.5);
                curve.specific.elasticity.value(0.5);
            }},
    };
}
INSTANTIATE_TEST_SUITE_P(slow_origin, pipeline_compiler_difficult_sensitivity_test_t, ValuesIn(slow_origin_cases()),
    test_name_generator_t<difficult_sensitivity_case_t>{});

// a large input scale moves a slow approach even closer to the origin, and a small one spreads it over the domain
auto scaled_slow_origin_cases() -> std::vector<difficult_sensitivity_case_t>
{
    using fixture_t = pipeline_compiler_difficult_sensitivity_test_t;
    return {
        {"synchronous_large_motivity_greatest_input_scale",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::synchronous_config_t>(curves);
                curve.common.scale.input.value(model::soft_limit);
                curve.specific.motivity.value(1000.0);
            }},
        {"synchronous_large_motivity_least_input_scale",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::synchronous_config_t>(curves);
                curve.common.scale.input.value(1.0 / model::soft_limit);
                curve.specific.motivity.value(1000.0);
            }},
        {"synchronous_small_gamma_greatest_input_scale",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::synchronous_config_t>(curves);
                curve.common.scale.input.value(model::soft_limit);
                curve.specific.gamma.value(0.001);
            }},
        {"synchronous_large_smooth_greatest_input_scale",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::synchronous_config_t>(curves);
                curve.common.scale.input.value(model::soft_limit);
                curve.specific.smooth.value(1.0);
            }},
        {"smooth_gain_low_elasticity_greatest_input_scale",
            [](model::curves_t& curves) {
                auto& curve = fixture_t::activate<fixture_t::smooth_gain_config_t>(curves);
                curve.common.scale.input.value(model::soft_limit);
                curve.specific.g_t.value(0.2);
                curve.specific.g_f.value(5.0);
                curve.specific.v_50.value(0.5);
                curve.specific.elasticity.value(0.5);
            }},
    };
}
INSTANTIATE_TEST_SUITE_P(scaled_slow_origin, pipeline_compiler_difficult_sensitivity_test_t,
    ValuesIn(scaled_slow_origin_cases()), test_name_generator_t<difficult_sensitivity_case_t>{});

// Configurations that are rejected before anything is constructed from them. Validation finds the same errors.
struct inadmissible_config_case_t
{
    char const* name;
    void (*author)(model::device_t& device, model::curves_t& curves);
    compiler_t::error_t error;
};

struct pipeline_compiler_inadmissible_config_test_t : pipeline_compiler_test_t,
                                                      WithParamInterface<inadmissible_config_case_t>
{
    static auto authored_error(construction::authored_validation_error_t error) -> compiler_t::error_t
    {
        return construction::authored_validation_result_t{.error = error};
    }

    static auto admission_error(model::construction::curve_admission_error_t error) -> compiler_t::error_t
    {
        using gain_error_t = std::variant_alternative_t<1, compiler_t::error_t>;
        return gain_error_t{.detail = error};
    }
};

TEST_P(pipeline_compiler_inadmissible_config_test_t, compilation_reports_reason_and_recovers)
{
    auto const valid_device = device;
    auto const valid_profile = profile;
    GetParam().author(device, profile.curves);

    auto const result = sut(device, profile);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
    EXPECT_TRUE(sut(valid_device, valid_profile));
}

TEST_P(pipeline_compiler_inadmissible_config_test_t, validation_reports_same_reason)
{
    GetParam().author(device, profile.curves);

    EXPECT_EQ(sut.validate(device, profile), compiler_t::validation_result_t{std::unexpected{GetParam().error}});
}

auto inadmissible_config_cases() -> std::vector<inadmissible_config_case_t>
{
    using fixture_t = pipeline_compiler_inadmissible_config_test_t;
    using authored_error_t = construction::authored_validation_error_t;
    using admission_error_t = model::construction::curve_admission_error_t;
    using model::curves_t;
    using model::device_t;

    static constexpr auto select_invalid_curve
        = [](curves_t& curves) { curves.active.value(static_cast<model::curve_id_t>(99)); };
    static constexpr auto author_unsupported_shaping = [](auto& config) { config.common.offset.begin.value(1.0); };

    return {
        {"dpi", [](device_t& device, curves_t&) { device.dpi.value(0); },
            fixture_t::authored_error(authored_error_t::dpi)},
        {"curve_id", [](device_t&, curves_t& curves) { select_invalid_curve(curves); },
            fixture_t::admission_error(admission_error_t::curve_id)},
        {"curve_interpretation",
            [](device_t&, curves_t& curves) {
                std::get<0>(curves.configs).interpretation.value(static_cast<curves::curve_interpretation_t>(99));
            },
            fixture_t::admission_error(admission_error_t::curve_interpretation)},
        {"offset_continuity",
            [](device_t&, curves_t& curves) {
                std::get<0>(curves.configs).common.offset.continuity.value(static_cast<transitions::continuity_t>(99));
            },
            fixture_t::admission_error(admission_error_t::offset_continuity)},
        {"unsupported_shaping",
            [](device_t&, curves_t& curves) { author_unsupported_shaping(std::get<0>(curves.configs)); },
            fixture_t::admission_error(admission_error_t::unsupported_shaping)},
        {"positioning_mode",
            [](device_t&, curves_t& curves) {
                std::get<0>(curves.configs).common.anchor.mode.value(static_cast<model::anchor_mode_t>(99));
            },
            fixture_t::admission_error(admission_error_t::positioning_mode)},
        {"fixed_anchor_negative",
            [](device_t&, curves_t& curves) {
                auto& anchor = std::get<0>(curves.configs).common.anchor;
                anchor.mode.value(model::anchor_mode_t::fixed);
                anchor.height.value(-1.0);
            },
            fixture_t::admission_error(admission_error_t::fixed_anchor_negative)},

        // the device is checked before the curves, and the curve's own config last
        {"dpi_and_curve_id",
            [](device_t& device, curves_t& curves) {
                device.dpi.value(0);
                select_invalid_curve(curves);
            },
            fixture_t::authored_error(authored_error_t::dpi)},
        {"unsupported_shaping_of_missing_curve",
            [](device_t&, curves_t& curves) {
                curves.active.value(model::curve_id_t::log_normal);
                std::get<1>(curves.configs).specific.accel_peak.value(0.0);
                author_unsupported_shaping(std::get<1>(curves.configs));
            },
            fixture_t::admission_error(admission_error_t::unsupported_shaping)},
    };
}
INSTANTIATE_TEST_SUITE_P(configs, pipeline_compiler_inadmissible_config_test_t, ValuesIn(inadmissible_config_cases()),
    test_name_generator_t<inadmissible_config_case_t>{});

TEST_F(pipeline_compiler_test_t, validation_accepts_config_that_compiles)
{
    EXPECT_TRUE(sut.validate(device, profile));
}

TEST_F(pipeline_compiler_test_t, validation_leaves_specific_config_to_compilation)
{
    profile.curves.active.value(model::curve_id_t::log_normal);
    std::get<1>(profile.curves.configs).specific.accel_peak.value(0.0);
    EXPECT_TRUE(sut.validate(device, profile));
}

// Configurations that have no curve. Compilation has to report the curve's own reason, then accept a corrected config.
struct invalid_curve_case_t
{
    char const* name;
    void (*author)(model::curves_t& curves); // selects and configures a curve
    model::authored_curve_error_t error;
};

struct pipeline_compiler_invalid_curve_test_t : pipeline_compiler_test_t, WithParamInterface<invalid_curve_case_t>
{};

TEST_P(pipeline_compiler_invalid_curve_test_t, reports_reason_and_recovers)
{
    using curve_error_t = model::authored_curve_error_t;
    auto const valid = profile;
    GetParam().author(profile.curves);

    auto const result = sut(device, profile);

    ASSERT_FALSE(result);
    auto const& error = std::get<1>(result.error()).detail;
    ASSERT_TRUE(std::holds_alternative<curve_error_t>(error));
    EXPECT_EQ(std::get<curve_error_t>(error), GetParam().error);

    EXPECT_TRUE(sut(device, valid));
}

auto invalid_curve_cases() -> std::vector<invalid_curve_case_t>
{
    using curve_id_t = model::curve_id_t;
    using curves::authored_parameter_error_t;
    using curves::log_normal_error_t;
    using curves::saturating_ramp_error_t;
    using curves::smooth_gain_error_t;

    return {
        {"log_normal_zero_peak",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::log_normal);
                std::get<1>(curves.configs).specific.accel_peak.value(0.0);
            },
            authored_parameter_error_t{"accel_peak"}},
        {"log_normal_limit_below_baseline",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::log_normal);
                std::get<1>(curves.configs).specific.limit.value(0.5);
            },
            log_normal_error_t::limit_not_above_baseline},
        {"saturating_ramp_limit_below_baseline",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::saturating_ramp);
                std::get<3>(curves.configs).specific.limit.value(0.5);
            },
            saturating_ramp_error_t::limit_not_above_baseline},
        {"saturating_ramp_unknown_profile",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::saturating_ramp);
                std::get<3>(curves.configs).specific.profile.value(static_cast<curves::saturating_ramp_profile_t>(99));
            },
            saturating_ramp_error_t::profile_invalid},
        {"smooth_gain_reversed_gains",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::smooth_gain);
                std::get<2>(curves.configs).specific.g_t.value(2.0);
            },
            smooth_gain_error_t::g_f_not_above_g_t},

        // the logarithms of these gains round to the same value, so the curve has no finite Hill exponent
        {"smooth_gain_adjacent_gains",
            [](model::curves_t& curves) {
                curves.active.value(curve_id_t::smooth_gain);
                auto& config = std::get<2>(curves.configs).specific;
                config.g_t.value(512.0);
                config.g_f.value(std::nextafter(512.0, 1024.0));
            },
            smooth_gain_error_t::hill_exponent_not_finite},
    };
}
INSTANTIATE_TEST_SUITE_P(configs, pipeline_compiler_invalid_curve_test_t, ValuesIn(invalid_curve_cases()),
    test_name_generator_t<invalid_curve_case_t>{});

// The rise of this ramp is so small that slope/rise overflows, but the curve is valid and nearly constant.
struct pipeline_compiler_tiny_rise_test_t : pipeline_compiler_test_t, WithParamInterface<curves::curve_interpretation_t>
{};

TEST_P(pipeline_compiler_tiny_rise_test_t, compiles_to_constant_gain)
{
    profile.curves.active.value(model::curve_id_t::saturating_ramp);
    auto& config = std::get<3>(profile.curves.configs);
    config.interpretation.value(GetParam());
    config.specific.baseline.value(0.0);
    config.specific.limit.value(1e-320);

    auto const result = sut(device, profile);

    ASSERT_TRUE(result);
    EXPECT_EQ(gain_at(*result, 0.0), 0.0);
    EXPECT_EQ(gain_at(*result, 100.0), 0.0);
}

INSTANTIATE_TEST_SUITE_P(interpretations, pipeline_compiler_tiny_rise_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// Places a critical point just below the domain end, which leaves a very narrow final interval. Where quadrature cannot
// resolve that interval, the integration partition omits the point. Synchronous is only a convenient way to do this,
// because it reports its sync speed as a critical point. The tests do not depend on what else it reports. The critical
// point builder's integration tests cover clusters of points.
struct pipeline_compiler_adjacent_knot_test_t : pipeline_compiler_test_t
{
    static constexpr auto domain_end
        = float_t{spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>::domain_end};

    static auto below(float_t x) -> float_t { return std::nextafter(x, float_t{0}); }

    auto compile(curves::curve_interpretation_t interpretation, float_t sync_speed) -> compiler_t::result_t
    {
        auto& synchronous = std::get<0>(profile.curves.configs);
        synchronous.interpretation.value(interpretation);
        synchronous.specific.sync_speed.value(sync_speed);
        return sut(device, profile);
    }
};

// the interval has no interior scalar
TEST_F(pipeline_compiler_adjacent_knot_test_t, sensitivity_accepts_knot_adjacent_to_domain_end)
{
    EXPECT_TRUE(compile(curves::curve_interpretation_t::sensitivity, below(domain_end)));
}

TEST_F(pipeline_compiler_adjacent_knot_test_t, gain_does_not_integrate_the_interval)
{
    EXPECT_TRUE(compile(curves::curve_interpretation_t::gain, below(domain_end)));
}

// one interior scalar is enough to split the interval, but not to resolve the rule's samples of it
TEST_F(pipeline_compiler_adjacent_knot_test_t, sensitivity_accepts_unresolved_knot)
{
    EXPECT_TRUE(compile(curves::curve_interpretation_t::sensitivity, below(below(domain_end))));
}

// the interval's own samples are resolved, so its unresolved halves are accepted as a structural limit or converge
TEST_F(pipeline_compiler_adjacent_knot_test_t, sensitivity_accepts_resolved_interval_with_unresolved_halves)
{
    auto knot = domain_end;
    for (auto step = 0; step < 150; ++step) knot = below(knot);

    EXPECT_TRUE(compile(curves::curve_interpretation_t::sensitivity, knot));
}

// a knot at the domain end bounds no interval of its own
TEST_F(pipeline_compiler_adjacent_knot_test_t, sensitivity_accepts_knot_at_domain_end)
{
    EXPECT_TRUE(compile(curves::curve_interpretation_t::sensitivity, domain_end));
}

} // namespace
} // namespace crv::pipeline::configuration
