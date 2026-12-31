// SPDX-License-Identifier: MIT

/// \file
/// \brief userspace compiler for authored runtime configuration
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/config.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/compiler.hpp>
#include <crv/pipeline/configuration/construction/config_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/pipeline/configuration/construction/output_transform_builder.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <expected>

namespace crv::pipeline::configuration {

class compiler_t
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using output_transform_builder_t
        = construction::output_transform_builder_t<decltype(pipeline_t::config_t{}.output_transform)>;
    using config_builder_t = construction::config_builder_t<construction::velocity_scale_builder_t,
        construction::half_life_builder_t, output_transform_builder_t>;
    using authored_validator_t = construction::authored_validator_t<construction::half_life_builder_t>;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<spline_policy_t::scalar_t>;
    using quadrature_rule_t = antiderivative_factory_t::default_rule_t;
    using critical_point_builder_t = model::construction::critical_point_builder_t<spline_policy_t::scalar_t,
        spline_policy_t::x_t, quadrature_rule_t>;
    using gain_target_builder_t = spline::gain_curve_target_builder_t;
    using sensitivity_target_builder_t = spline::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using spline_factory_t
        = spline::spline_factory_t<spline_policy_t, spline::spline_generator_factory_t<spline_policy_t>>;
    using curve_factory_t = model::authored_curve_factory_t<spline_policy_t::scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<spline_policy_t::scalar_t>;
    using curve_builder_t = model::construction::authored_curve_builder_t<spline_policy_t::scalar_t,
        model::construction::curve_admitter_t, curve_factory_t, common_output_builder_t>;
    using target_builder_t
        = model::construction::interpreted_target_builder_t<spline_policy_t::scalar_t, spline_policy_t::x_t,
            curve_builder_t, critical_point_builder_t, gain_target_builder_t, sensitivity_target_builder_t>;
    using gain_compiler_t = construction::gain_compiler_t<spline_policy_t, target_builder_t, spline_factory_t>;
    using construction_compiler_t
        = construction::compiler_t<authored_validator_t, config_builder_t, gain_compiler_t, pipeline_t::validator_t>;

    // These limits are fixed here and proven valid, so neither spline::gain_tolerance_error_t nor
    // quadrature::adaptive_argument_error_t is a compilation error.
    static_assert(spline::gain_tolerance_to_integral_tolerance(spline_policy_t::scalar_t{spline_policy_t::domain_end},
                      spline_policy_t::sensitivity_gain_tolerance)
        > spline_policy_t::scalar_t{0});
    static_assert(spline_policy_t::sensitivity_depth_limit >= int_t{0});
    static_assert(spline_policy_t::scalar_t{0} < spline_policy_t::sensitivity_first_query
        && spline_policy_t::sensitivity_first_query < spline_policy_t::domain_end);

public:
    using error_t = construction_compiler_t::error_t;
    using result_t = construction_compiler_t::result_t;
    using validation_result_t = std::expected<void, error_t>;
    using quality_report_t = construction_compiler_t::quality_report_t;
    using product_t = construction_compiler_t::product_t;

    /// validates everything except the active curve's specific config, which only compilation constructs
    ///
    /// An error is the one that compiling the same device and profile would report.
    auto validate(model::device_t const& device, model::profile_t const& profile) const -> validation_result_t
    {
        auto const authored_result = compiler_.validate_authored(device, profile);
        if (!authored_result) return std::unexpected{error_t{authored_result}};

        auto const admission = compiler_.compile_gain.build_target.build_curve.admit_curves(profile.curves);
        if (!admission) return std::unexpected{error_t{gain_compiler_t::error_t{.detail = admission.error()}}};

        return {};
    }

    auto operator()(model::device_t const& device, model::profile_t const& profile) const -> result_t
    {
        return compiler_(device, profile);
    }

private:
    construction_compiler_t compiler_{
        .validate_authored = authored_validator_t{.build_half_life = construction::half_life_builder_t{}},
        .build_config = config_builder_t{
            .build_velocity_scale = construction::velocity_scale_builder_t{},
            .build_half_life = construction::half_life_builder_t{},
            .build_output_transform = output_transform_builder_t{},
        },
        .compile_gain = gain_compiler_t{
            .build_target = target_builder_t{
                .build_curve = curve_builder_t{
                    .admit_curves = model::construction::curve_admitter_t{},
                    .create_curve = curve_factory_t{},
                    // the fitted spline may stray from the curve by this much anyway, even below zero
                    .shape_curve = common_output_builder_t{
                        .negative_output_tolerance = spline_policy_t::spline_gain_tolerance,
                    },
                },
                .build_critical_points = critical_point_builder_t{.rule = quadrature_rule_t{}},
                .build_gain_target = gain_target_builder_t{},
                .build_sensitivity_target = sensitivity_target_builder_t{
                    .build_antiderivative = antiderivative_factory_t{},
                    .gain_tolerance = spline_policy_t::sensitivity_gain_tolerance,
                    .first_query = spline_policy_t::sensitivity_first_query,
                    .depth_limit = spline_policy_t::sensitivity_depth_limit,
                },
            },
            .build_spline = spline_factory_t{.create_generator = spline::spline_generator_factory_t<spline_policy_t>{}},
        },
        .validate_runtime = pipeline_t::validator_t{},
    };
};

} // namespace crv::pipeline::configuration
