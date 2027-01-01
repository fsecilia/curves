// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for production mathematical targets
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curve_format.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/target/default_target_policy.hpp>

namespace crv::pipeline::configuration {

/// chooses the components and the numerical policy that build a production target
///
/// The compiler builds its targets with this. A consumer that needs the same target but no spline can do so too, and
/// gets the same function, integrated to the same accuracy.
class target_composition_t
{
public:
    using policy_t = target::default_target_policy_t<float_t, prod_curve_format_t::x_t>;
    using scalar_t = policy_t::scalar_t;

private:
    using curve_admitter_t = model::construction::curve_admitter_t;
    using curve_factory_t = model::authored_curve_factory_t<scalar_t>;
    using common_input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<scalar_t>;
    using curve_builder_t = model::construction::authored_curve_builder_t<scalar_t, curve_admitter_t, curve_factory_t,
        common_input_builder_t, common_output_builder_t>;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using quadrature_rule_t = antiderivative_factory_t::default_rule_t;
    using critical_point_builder_t = model::construction::critical_point_builder_t<scalar_t, quadrature_rule_t>;
    using gain_target_builder_t = target::gain_curve_target_builder_t;
    using sensitivity_target_builder_t = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;

    // These limits are fixed here and proven valid, so a target cannot fail with target::gain_tolerance_error_t or
    // quadrature::adaptive_argument_error_t.
    static_assert(target::gain_tolerance_to_integral_tolerance(
                      scalar_t{policy_t::domain_end}, policy_t::sensitivity_gain_tolerance)
        > scalar_t{0});
    static_assert(policy_t::sensitivity_depth_limit >= int_t{0});
    static_assert(
        scalar_t{0} < policy_t::sensitivity_first_query && policy_t::sensitivity_first_query < policy_t::domain_end);

public:
    using builder_t = model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t,
        critical_point_builder_t, gain_target_builder_t, sensitivity_target_builder_t>;

    /// production targets are built over [0, domain_end]
    static constexpr auto domain_end = scalar_t{policy_t::domain_end};

    static auto create_builder() -> builder_t
    {
        return {
            .build_curve = curve_builder_t{
                .admit_curves = curve_admitter_t{},
                .create_curve = curve_factory_t{},
                .shape_input = common_input_builder_t{},
                // a published gain may stray from the curve by this much anyway, even below zero
                .shape_curve = common_output_builder_t{
                    .negative_output_tolerance = policy_t::gain_tolerance,
                },
            },
            .build_critical_points = critical_point_builder_t{.rule = quadrature_rule_t{}},
            .build_gain_target = gain_target_builder_t{},
            .build_sensitivity_target = sensitivity_target_builder_t{
                .build_antiderivative = antiderivative_factory_t{},
                .gain_tolerance = policy_t::sensitivity_gain_tolerance,
                .first_query = policy_t::sensitivity_first_query,
                .depth_limit = policy_t::sensitivity_depth_limit,
            },
        };
    }
};

} // namespace crv::pipeline::configuration
