// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/fixed/io.hpp>
#include <crv/math/fixed/quantizer.hpp>
#include <crv/math/int_traits.hpp>
#include <crv/math/integer.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/polynomial.hpp>
#include <crv/math/rounding_mode.hpp>
#include <crv/math/shifter.hpp>
#include <crv/priority_queue.hpp>
#include <crv/spline/construction/segment/amr/approximant.hpp>
#include <crv/spline/construction/segment/amr/approximation_assessor.hpp>
#include <crv/spline/construction/segment/amr/bisection.hpp>
#include <crv/spline/construction/segment/amr/error_metric.hpp>
#include <crv/spline/construction/segment/amr/final_endpoint_acceptance.hpp>
#include <crv/spline/construction/segment/amr/interval.hpp>
#include <crv/spline/construction/segment/amr/node_generator.hpp>
#include <crv/spline/construction/segment/amr/residual_estimator.hpp>
#include <crv/spline/construction/segment/amr/subdivision.hpp>
#include <crv/spline/construction/segment/amr/subdivision_geometry.hpp>
#include <crv/spline/construction/segment/coefficient_quantizer.hpp>
#include <crv/spline/construction/segment/field_packer.hpp>
#include <crv/spline/construction/segment/horner_candidate.hpp>
#include <crv/spline/construction/segment/horner_exponent_search.hpp>
#include <crv/spline/construction/segment/local_coordinate.hpp>
#include <crv/spline/construction/segment/right_gain_slope_calculator.hpp>
#include <crv/spline/construction/segment/segment_factory.hpp>
#include <crv/spline/construction/segment/segment_packer.hpp>
#include <crv/spline/construction/segment/segment_quantizer.hpp>
#include <crv/spline/construction/spline/amr/assembler.hpp>
#include <crv/spline/construction/spline/amr/refinement_pool_seeder.hpp>
#include <crv/spline/construction/spline/amr/refinement_report.hpp>
#include <crv/spline/construction/spline/amr/refiner.hpp>
#include <crv/spline/construction/spline/amr/seed/subdomain_factory.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/construction/spline/amr/typestates.hpp>
#include <crv/spline/construction/spline/amr/workspace.hpp>
#include <crv/spline/construction/spline/tangent_extender.hpp>
#include <crv/spline/construction/weight_functions/hyperbolic_decay.hpp>
#include <crv/spline/construction/weight_functions/uniform.hpp>
#include <crv/spline/segment.hpp>
#include <crv/spline/segment_locator.hpp>
#include <crv/spline/spline.hpp>
#include <crv/spline/tangent_extension.hpp>
#include <concepts>
#include <cstddef>
#include <type_traits>

namespace crv::spline {

template <std::floating_point t_scalar_t, typename t_pipeline_config_t> struct default_spline_policy_t
{
    using scalar_t = t_scalar_t;
    using pipeline_config_t = t_pipeline_config_t;
    using x_t = pipeline_config_t::x_t;
    using y_t = pipeline_config_t::y_t;

    // bounds and constraints
    static constexpr auto depth_max = 4;
    static constexpr auto log2_domain_end = 8;

    // minimum width of optional refinement: 2^-16, or 1/32 of the split below 2^-11
    static constexpr auto log2_min_width = -16;
    static constexpr auto log2_min_width_ratio = -5;

    static constexpr auto y_limit_value = int_t{1000};
    static constexpr auto y_limit = scalar_t{y_limit_value};
    static constexpr auto max_segment_count = 1 << (depth_max * 2);
    static constexpr auto domain_end = 1 << log2_domain_end;
    static constexpr auto domain_end_fixed = x_t{1} << log2_domain_end;
    static constexpr auto y_limit_fixed = y_t{y_limit_value};

    // Largest gain error to publish without a warning. Refinement stops once a segment is within it.
    //
    // This is a tuning parameter, and its value is provisional. It was chosen for a much earlier spline fitting a
    // single curve, and has not been tuned since. Expect it to change. Nothing else may assume or repeat its value.
    // Use this constant, or a multiple of it, for anything meant to follow it.
    static constexpr auto spline_gain_tolerance = scalar_t{2e-6};

    // Gain error that quadrature refines toward, which is also provisional. It is far enough below the spline's
    // tolerance that the spline has an accurate target to fit.
    static constexpr auto sensitivity_gain_tolerance = scalar_t{1e-10};
    static constexpr auto sensitivity_depth_limit = int_t{64};
    static_assert(sensitivity_gain_tolerance < spline_gain_tolerance);

    // Construction only queries curves at fixed coordinates, so the first positive query is one quantum.
    //
    // This is from_fixed(x_t::literal(1)), which is not a constant expression. The storage of 1 counts the quanta in
    // it.
    static constexpr auto sensitivity_first_query = scalar_t{1} / static_cast<scalar_t>(x_t{1}.value);

    // layout configuration
    static constexpr auto segment_layout = pipeline_config_t::segment_layout;

    // fundamental traits
    using unpacked_field_t = unpacked_field_t<int_t>;
    using traits_t = traits_t<unpacked_field_t, y_t>;
    using significand_t = traits_t::significand_t;
    using packed_field_t = traits_t::packed_field_t;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using packed_segment_t = traits_t::packed_segment_t;

    // math components
    using cubic_t = crv::cubic_t<scalar_t>;
    using error_norm_t = error_metric_t;
    using weight_function_t = weight_functions::hyperbolic_decay_t<scalar_t>;

    // segment pipeline
    using segment_evaluator_t = crv::spline::segment_evaluator_t<traits_t, x_t, y_t>;
    using field_unpacker_t = crv::spline::field_unpacker_t<unpacked_field_t>;
    using segment_unpacker_t
        = crv::spline::segment_unpacker_t<packed_segment_t, unpacked_segment_t, field_unpacker_t, segment_layout>;
    using segment_t = crv::spline::segment_t<traits_t, x_t, segment_unpacker_t, segment_evaluator_t>;
    using bounds_shifter_t = shifter_t<rounding_modes::shr::fast::nearest_up>;
    using bounds_propagator_t = horner_bounds_propagator_t<significand_t, bounds_shifter_t>;
    using segment_validator_t = crv::spline::segment_validator_t<traits_t, x_t, y_t, bounds_propagator_t>;

    // The validator's range proof assumes its shifter rounds exactly as the evaluator's shifts do.
    static_assert(std::same_as<bounds_shifter_t, shifter_t<segment_evaluator_t::shift_rounding_mode>>);

    static_assert(sizeof(packed_segment_t) == 32);
    static_assert(sizeof(segment_t) == 32);
    static_assert(64 % sizeof(segment_t) == 0);
    static_assert(64 / sizeof(segment_t) == 2);
    static_assert(std::is_trivially_copyable_v<packed_segment_t>);
    static_assert(std::is_trivially_copyable_v<segment_t>);
    using subdomain_t = crv::spline::subdomain_t<scalar_t, x_t>;
    using interval_t = crv::spline::interval_t<subdomain_t, segment_t>;

    // quantization and packing
    using float_extractor_t = float_extractor_t<scalar_t>;
    using field_packer_t = crv::spline::field_packer_t<packed_field_t>;
    using coefficient_shifter_t = shifter_t<rounding_modes::shr::nearest_even>;
    using coefficient_quantizer_t = crv::spline::coefficient_quantizer_t<significand_t, coefficient_shifter_t>;
    using candidate_builder_t
        = horner_candidate_builder_t<traits_t, x_t, segment_layout, coefficient_quantizer_t, segment_validator_t>;
    using exponent_search_t
        = horner_exponent_search_t<traits_t, x_t, segment_layout, coefficient_quantizer_t, candidate_builder_t>;
    using segment_quantizer_t
        = crv::spline::segment_quantizer_t<unpacked_segment_t, float_extractor_t, exponent_search_t, x_t>;
    using segment_packer_t
        = crv::spline::segment_packer_t<packed_segment_t, unpacked_segment_t, field_packer_t, segment_layout>;
    using segment_factory_t = crv::spline::segment_factory_t<segment_t, segment_quantizer_t, segment_packer_t>;

    // amr
    using refinement_pool_t = priority_queue_t<std::vector<interval_t>, crv::spline::interval_priority_less_t>;

    // interior residual nodes
    //
    // The count is odd so the center is sampled. For the leading Hermite error term, 9 nodes read at least 98% of the
    // peak gain error on any segment. This is not a bound: higher-order error can hide more of its peak between nodes.
    static constexpr auto residual_node_count = int_t{9};
    static_assert(residual_node_count % 2 == 1);
    using node_generator_t = crv::spline::node_generator_t<scalar_t, residual_node_count>;

    using residual_estimator_t
        = crv::spline::residual_estimator_t<scalar_t, node_generator_t, error_norm_t, weight_function_t>;
    using hermite_converter_t = hermite_converter_t<scalar_t>;
    using approximant_t = crv::spline::approximant_t<scalar_t, segment_t>;
    using approximant_factory_t = crv::spline::approximant_factory_t<approximant_t>;
    using local_coordinate_converter_t = crv::spline::local_coordinate_converter_t<scalar_t>;
    using right_gain_slope_calculator_t = crv::spline::right_gain_slope_calculator_t<scalar_t, x_t, unpacked_segment_t>;
    using final_endpoint_acceptance_t = crv::spline::final_endpoint_acceptance_t<y_t, scalar_t>;
    using interval_factory_t = crv::spline::interval_factory_t<interval_t, segment_factory_t,
        right_gain_slope_calculator_t, segment_validator_t, final_endpoint_acceptance_t, approximant_factory_t,
        hermite_converter_t, local_coordinate_converter_t, residual_estimator_t, domain_end_fixed, y_limit_fixed>;
    using bisection_t = crv::spline::bisection_t<subdomain_t>;
    using bisector_t = crv::spline::bisector_t<bisection_t>;
    using approximation_assessor_t = crv::spline::approximation_assessor_t<scalar_t>;
    using subdivision_geometry_classifier_t
        = crv::spline::subdivision_geometry_classifier_t<x_t, log2_min_width, log2_min_width_ratio>;
    using subdivision_t = crv::spline::subdivision_t<interval_t>;
    using subdivider_t = crv::spline::subdivider_t<subdivision_t, bisector_t, interval_factory_t>;

    // assembly
    using segment_locator_t = crv::spline::segment_locator_t<x_t, depth_max>;
    using segment_locator_validator_t = segment_locator_t::validator_t;
    using workspace_t = crv::spline::workspace_t<interval_t, crv::spline::interval_priority_less_t, max_segment_count>;
    using refinement_report_t = crv::spline::refinement_report_t<scalar_t, x_t>;
    using typestates_t = crv::spline::typestates_t<workspace_t, refinement_report_t>;
    using extended_tangent_t = crv::spline::extended_tangent_t<x_t, y_t, unpacked_field_t>;
    using tangent_validator_t = extended_tangent_t::validator_t;
    using tangent_extender_t
        = crv::spline::tangent_extender_t<interval_t, extended_tangent_t, float_extractor_t, tangent_validator_t>;

    // orchestrators
    using assembler_t = crv::spline::assembler_t<typename typestates_t::unassembled_t, interval_t,
        crv::spline::interval_sorter_t, crv::spline::segment_projector_t, crv::spline::locator_key_preparer_t,
        segment_locator_validator_t, tangent_extender_t, domain_end>;
    using refiner_t = crv::spline::refiner_t<typename typestates_t::unrefined_t, subdivider_t, approximation_assessor_t,
        subdivision_geometry_classifier_t, max_segment_count>;
    using subdomain_factory_t = crv::spline::seed::subdomain_factory_t<x_t, subdomain_t>;
    using refinement_pool_seeder_t = crv::spline::refinement_pool_seeder_t<typename typestates_t::unseeded_t,
        subdomain_factory_t, interval_factory_t, max_segment_count, log2_domain_end>;

    // final target
    using spline_t = crv::spline::spline_t<segment_t, extended_tangent_t, segment_locator_t>;
    static_assert(alignof(spline_t) >= 64);
    static_assert(offsetof(spline_t, segments) % 64 == 0);
    using spline_generator_t = crv::spline::spline_generator_t<scalar_t, x_t, spline_t, typestates_t, refinement_pool_t,
        refinement_pool_seeder_t, refiner_t, assembler_t>;
};

} // namespace crv::spline
