// SPDX-License-Identifier: MIT

/// \file
/// \brief fits faded offsets with the production quadrature and spline construction
///
/// The production compiler does not compose offsets yet, so the composed curve is injected. Every later stage is the
/// production one.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/shaping/domain_warp_curve.hpp>
#include <crv/shaping/input_affine_curve.hpp>
#include <crv/shaping/onset_fade_curve.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/shaping/transforms/input_affine.hpp>
#include <crv/shaping/transforms/onset_fade.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/smoothstep.hpp>
#include <gmock/gmock.h>
#include <utility>

namespace crv::pipeline::configuration::construction {
namespace {

struct onset_fade_integration_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using interpretation_t = curves::curve_interpretation_t;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using common_input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<scalar_t>;
    using fade_t = shaping::transforms::onset_fade_t<scalar_t>;
    using input_affine_t = shaping::transforms::input_affine_t<scalar_t>;
    using warp_t = shaping::transforms::domain_warp_t<scalar_t, transitions::smoothstep_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    // replaces the configured curve with a composed one
    template <typename curve_t> struct composed_curve_builder_t
    {
        using error_t = common_output_builder_t::error_t;

        curve_t curve;

        auto operator()(auto const&, model::common_curve_config_t const& config, scalar_t domain_end) const
        {
            auto const shape_curve
                = common_output_builder_t{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};
            return shape_curve(shaping::curve_evaluator_t{curve}, config, domain_end);
        }
    };

    // compiles the curve and reports whether both the integration and every spline interval met the gain tolerance
    template <typename curve_t> static auto fits(curve_t curve, interpretation_t interpretation) -> bool
    {
        using curve_builder_t
            = model::construction::authored_curve_builder_t<scalar_t, model::construction::curve_admitter_t,
                model::authored_curve_factory_t<scalar_t>, common_input_builder_t, composed_curve_builder_t<curve_t>>;
        using gain_compiler_t = construction::gain_compiler_t<spline_policy_t,
            model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t,
                model::construction::critical_point_builder_t<scalar_t, antiderivative_factory_t::default_rule_t>,
                target::gain_curve_target_builder_t,
                target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>>,
            gain_fitter_t<spline_policy_t,
                spline::spline_factory_t<spline_policy_t, spline::spline_generator_factory_t<spline_policy_t>>>>;

        auto const compile = gain_compiler_t{
            .build_target = {
                .build_curve = {
                    .admit_curves = {},
                    .create_curve = {},
                    .shape_input = {},
                    .shape_curve = {std::move(curve)},
                },
                .build_critical_points = {},
                .build_gain_target = {},
                .build_sensitivity_target = {
                    .build_antiderivative = {},
                    .gain_tolerance = spline_policy_t::target_policy_t::sensitivity_gain_tolerance,
                    .first_query = spline_policy_t::target_policy_t::sensitivity_first_query,
                    .depth_limit = spline_policy_t::target_policy_t::sensitivity_depth_limit,
                },
            },
            .fit_gain = {.build_spline = {.create_generator = {}}},
        };

        auto curves = model::curves_t{};
        std::get<0>(curves.configs).interpretation.value(interpretation);
        auto gain = pipeline_t::gain_t{};
        auto const report = compile(gain, curves);
        return report && report->spline.counts.above_effective_tolerance() == 0 && !report->integration_warning();
    }

    template <typename curve_t> static auto offset(curve_t curve, scalar_t begin, scalar_t width, scalar_t scale = 1.0)
    {
        using scaled_curve_t = shaping::input_affine_curve_t<input_affine_t, curve_t>;
        return shaping::domain_warp_curve_t<warp_t, scaled_curve_t>{warp_t::construct(begin, width, {}).value(),
            scaled_curve_t{input_affine_t::construct(scale, 0.0).value(), std::move(curve)}};
    }

    template <typename curve_t> static auto fade(curve_t curve, scalar_t begin)
    {
        return shaping::onset_fade_curve_t<fade_t, curve_t>{
            fade_t::construct(begin, domain_end).value(), std::move(curve)};
    }

    static auto power_law(scalar_t power)
    {
        using power_law_t = curves::power_law_t<scalar_t>;
        return power_law_t::construct(power_law_t::params_t{.unit_speed = 10.0, .power = power}).value();
    }

    static auto synchronous(scalar_t sync_speed, scalar_t smooth)
    {
        using synchronous_t = curves::synchronous_t<scalar_t>;
        auto config = curves::synchronous_config_t{};
        config.sync_speed.value(sync_speed);
        config.smooth.value(smooth);
        return synchronous_t::construct(curves::to_params<scalar_t>(config)).value();
    }
};

// --------------------------------------------------------------------------------------------------------------------
// steep onsets
// --------------------------------------------------------------------------------------------------------------------

struct onset_fade_steep_case_t
{
    char const* name;
    float_t power;
    float_t begin;
    float_t width;
    curves::curve_interpretation_t interpretation;
};

struct onset_fade_steep_integration_test_t : onset_fade_integration_test_t, WithParamInterface<onset_fade_steep_case_t>
{
    scalar_t const begin = GetParam().begin;

    auto literal() const { return offset(power_law(GetParam().power), begin, GetParam().width); }
};

TEST_P(onset_fade_steep_integration_test_t, faded_onset_fits)
{
    EXPECT_TRUE(fits(fade(literal(), begin), GetParam().interpretation));
}

onset_fade_steep_case_t const onset_fade_steep_cases[] = {
    {"hard_gain", 0.1, 16.0, 0.0, curves::curve_interpretation_t::gain},
    {"hard_sensitivity", 0.1, 16.0, 0.0, curves::curve_interpretation_t::sensitivity},
    {"narrow_release_gain", 0.25, 0.1, 0.001, curves::curve_interpretation_t::gain},
    {"narrow_release_sensitivity", 0.1, 0.1, 0.001, curves::curve_interpretation_t::sensitivity},
    {"wide_release_gain", 0.1, 1.0, 1.0, curves::curve_interpretation_t::gain},
    {"wide_release_sensitivity", 0.05, 1.0, 1.0, curves::curve_interpretation_t::sensitivity},
};
INSTANTIATE_TEST_SUITE_P(cases, onset_fade_steep_integration_test_t, ValuesIn(onset_fade_steep_cases),
    test_name_generator_t<onset_fade_steep_case_t>{});

// Without the fade, no gain curve here fits. Integration smooths a sensitivity before the spline sees it, so whether
// that fits depends on how tight the spline tolerance is.
struct onset_fade_steep_gain_integration_test_t : onset_fade_steep_integration_test_t
{};

TEST_P(onset_fade_steep_gain_integration_test_t, literal_onset_does_not_fit)
{
    EXPECT_FALSE(fits(literal(), GetParam().interpretation));
}

onset_fade_steep_case_t const onset_fade_steep_gain_cases[] = {
    {"hard", 0.1, 16.0, 0.0, curves::curve_interpretation_t::gain},
    {"narrow_release", 0.25, 0.1, 0.001, curves::curve_interpretation_t::gain},
    {"wide_release", 0.1, 1.0, 1.0, curves::curve_interpretation_t::gain},
};
INSTANTIATE_TEST_SUITE_P(cases, onset_fade_steep_gain_integration_test_t, ValuesIn(onset_fade_steep_gain_cases),
    test_name_generator_t<onset_fade_steep_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// nested critical points and the domain end
// --------------------------------------------------------------------------------------------------------------------

struct onset_fade_interpretation_integration_test_t : onset_fade_integration_test_t,
                                                      WithParamInterface<curves::curve_interpretation_t>
{};

// cells can shrink toward 0, so this onset needs no fade to fit, but a width always comes with one
TEST_P(onset_fade_interpretation_integration_test_t, fits_release_without_hold)
{
    EXPECT_TRUE(fits(fade(offset(power_law(0.1), 0.0, 1.0), 0.0), GetParam()));
}

// the input scale puts the cusp at 0.6 of the support
TEST_P(onset_fade_interpretation_integration_test_t, fits_scaled_cusp_inside_support)
{
    static constexpr auto sync_speed = scalar_t{0.5};
    auto const scale = sync_speed / (scalar_t{0.6} * fade_t::max_width);
    EXPECT_TRUE(fits(fade(offset(synchronous(sync_speed, 1.0), 1.0, 0.0, scale), 1.0), GetParam()));
}

// the release ends one step from the cusp
TEST_P(onset_fade_interpretation_integration_test_t, fits_nearly_coincident_points)
{
    EXPECT_TRUE(fits(fade(offset(synchronous(0.035, 0.5), 0.1, 0.1, 0.7), 0.1), GetParam()));
}

// the whole fade lies in the last representable step of the domain
TEST_P(onset_fade_interpretation_integration_test_t, fits_offset_adjacent_to_domain_end)
{
    static constexpr auto begin = scalar_t{0x1.fffffffffffffp7};
    EXPECT_TRUE(fits(fade(offset(power_law(1.0), begin, 0.0), begin), GetParam()));
}

INSTANTIATE_TEST_SUITE_P(interpretations, onset_fade_interpretation_integration_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

} // namespace
} // namespace crv::pipeline::configuration::construction
