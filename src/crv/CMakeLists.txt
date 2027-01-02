# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Frank Secilia
#
# main library definition
#
# This file contains the main library. It contains just about all of the code other than the kernel module itself,
# tests, and ui.

#
# source files
#

# files specific to the library
set(lib_files
    bit.hpp
    concepts.hpp
    curves/authored_parameter.hpp
    curves/concepts.hpp
    curves/curve_interpretation.hpp
    curves/curve_interpretation_reflection.hpp
    curves/domain.hpp
    curves/traits.hpp
    curves/expm1/expm1.hpp
    curves/log_normal/log_normal.hpp
    curves/log_normal/log_normal_config.hpp
    curves/power_law/power_law.hpp
    curves/power_law/power_law_config.hpp
    curves/reversed_hyperbola/reversed_hyperbola.hpp
    curves/saturating_ramp/saturating_ramp.hpp
    curves/saturating_ramp/saturating_ramp_config.hpp
    curves/smooth_gain/smooth_gain.hpp
    curves/smooth_gain/smooth_gain_config.hpp
    curves/synchronous/synchronous.hpp
    curves/synchronous/synchronous_config.hpp
    diagnostic_exception.hpp
    diagnostic_list.hpp
    i18n.cpp
    i18n.hpp
    io/unique_fd.hpp
    math/arg_min_max.hpp
    math/compensated_accumulator.hpp
    math/complex_traits.hpp
    math/complex.hpp
    math/conjugate_quantizer.hpp
    math/elementwise_max.hpp
    math/error_metrics.hpp
    math/fixed/fixed_limits.hpp
    math/fixed/float_conversions.hpp
    math/fixed/io.hpp
    math/fixed/quantizer.hpp
    math/float_limits.hpp
    math/inverse.hpp
    math/io.cpp
    math/io.hpp
    math/jet/jet.hpp
    math/lambert.hpp
    math/polynomial.hpp
    math/stats.hpp
    model/authored_curve.hpp
    model/config.hpp
    model/config_store.hpp
    model/construction/authored_curve_builder.hpp
    model/construction/common_input_builder.hpp
    model/construction/common_output_builder.hpp
    model/construction/critical_point_builder.hpp
    model/construction/curve_admitter.hpp
    model/construction/interpreted_target_builder.hpp
    model/curves.hpp
    overloaded.hpp
    pipeline/configuration/compiled_configuration.hpp
    pipeline/configuration/compiler.hpp
    pipeline/configuration/construction/authored_validator.hpp
    pipeline/configuration/construction/compiler.hpp
    pipeline/configuration/construction/config_builder.hpp
    pipeline/configuration/construction/gain_compiler.hpp
    pipeline/configuration/construction/gain_fitter.hpp
    pipeline/configuration/construction/gain_quality_report.hpp
    pipeline/configuration/construction/output_transform_builder.hpp
    pipeline/configuration/construction/retained_interpreted_target.hpp
    pipeline/configuration/construction/retained_target_builder.hpp
    pipeline/configuration/construction/thrown_diagnostics.hpp
    pipeline/configuration/retained_target.hpp
    pipeline/configuration/retained_target_composition.hpp
    pipeline/configuration/runtime.hpp
    pipeline/configuration/spline_composition.hpp
    pipeline/configuration/target_composition.hpp
    pipeline/control/client.hpp
    pipeline/control/session.hpp
    pipeline/control/linux_io.cpp
    pipeline/control/linux_io.hpp
    priority_queue.hpp
    quadrature/adaptive_argument_error.hpp
    quadrature/adaptive_error.hpp
    quadrature/antiderivative.hpp
    quadrature/antiderivative_cache.hpp
    quadrature/antiderivative_cache_error.hpp
    quadrature/antiderivative_error.hpp
    quadrature/construction/adaptive_integrator.hpp
    quadrature/construction/antiderivative_cache_builder.hpp
    quadrature/construction/assessable_interval.hpp
    quadrature/construction/barycentric_interpolant.hpp
    quadrature/construction/bisector.hpp
    quadrature/construction/evaluation_noise_allowance.hpp
    quadrature/construction/gap_audit.hpp
    quadrature/construction/monotone_refinement_policy.hpp
    quadrature/construction/origin_allowance.hpp
    quadrature/construction/parent_audit.hpp
    quadrature/construction/residual_audit.hpp
    quadrature/construction/sampled_integral.hpp
    quadrature/construction/segment.hpp
    quadrature/construction/stack_seeder.hpp
    quadrature/construction/subdivider.hpp
    quadrature/integral.hpp
    quadrature/mean_error.hpp
    quadrature/monotone_antiderivative_factory.hpp
    quadrature/partition.hpp
    quadrature/rule_error.hpp
    quadrature/rules.hpp
    reflection/constraints.hpp
    reflection/enum.hpp
    reflection/param.hpp
    sequential_enum_name_map.hpp
    serialization/deserializer.hpp
    serialization/exceptions.cpp
    serialization/exceptions.hpp
    serialization/reader.hpp
    serialization/serializer.hpp
    serialization/toml/archive.cpp
    serialization/toml/archive.hpp
    serialization/toml/concepts.hpp
    serialization/toml/error_reporting.cpp
    serialization/toml/error_reporting.hpp
    serialization/toml/reader_adapter.hpp
    serialization/toml/toml.hpp
    serialization/toml/unread_settings.cpp
    serialization/toml/unread_settings.hpp
    serialization/toml/writer_adapter.hpp
    serialization/writer.hpp
    shaping/critical_point_error.hpp
    shaping/curve_evaluator.hpp
    shaping/domain_warp_curve.hpp
    shaping/input_affine_curve.hpp
    shaping/limited_curve.hpp
    shaping/onset_fade_curve.hpp
    shaping/output_positioned_curve.hpp
    shaping/output_scaled_curve.hpp
    shaping/output_validated_curve.hpp
    shaping/shaped_curve.hpp
    shaping/transforms/domain_warp.hpp
    shaping/transforms/input_affine.hpp
    shaping/transforms/limiter.hpp
    shaping/transforms/onset_fade.hpp
    shaping/transforms/output_position.hpp
    shaping/transforms/output_scale.hpp
    spline/construction/error.hpp
    spline/construction/residual_error.hpp
    spline/construction/segment_polynomial_error.hpp
    spline/construction/spline_partition.hpp
    spline/construction/spline_tolerance_error.hpp
    spline/construction/segment/amr/approximant.hpp
    spline/construction/segment/amr/approximation_assessor.hpp
    spline/construction/segment/amr/bisection.hpp
    spline/construction/segment/amr/error_metric.hpp
    spline/construction/segment/amr/interval.hpp
    spline/construction/segment/amr/node_generator.hpp
    spline/construction/segment/amr/residual_estimator.hpp
    spline/construction/segment/amr/subdivision_geometry.hpp
    spline/construction/segment/amr/subdivision.hpp
    spline/construction/segment/amr/transfer_sample.hpp
    spline/construction/segment/field_packer.hpp
    spline/construction/segment/local_coordinate.hpp
    spline/construction/segment/right_gain_slope_calculator.hpp
    spline/construction/segment/segment_factory.hpp
    spline/construction/segment/segment_packer.hpp
    spline/construction/segment/coefficient_quantizer.hpp
    spline/construction/segment/horner_candidate.hpp
    spline/construction/segment/horner_exponent_search.hpp
    spline/construction/segment/segment_quantizer.hpp
    spline/construction/spline/amr/assembler.hpp
    spline/construction/spline/amr/refinement_pool_seeder.hpp
    spline/construction/spline/amr/refinement_report.hpp
    spline/construction/spline/amr/refiner.hpp
    spline/construction/spline/amr/seed/subdomain_factory.hpp
    spline/construction/spline/amr/spline_generator.hpp
    spline/construction/spline/amr/typestates.hpp
    spline/construction/spline/amr/workspace.hpp
    spline/construction/spline/tangent_extender.hpp
    spline/construction/weight_functions/exponential_decay.hpp
    spline/construction/weight_functions/hyperbolic_decay.hpp
    spline/construction/weight_functions/uniform.hpp
    spline/default_spline_policy.hpp
    spline/spline_factory.hpp
    target/curve_target.hpp
    target/curve_target_error.hpp
    target/default_target_policy.hpp
    target/gain_tolerance_error.hpp
    target/trace_sampler.hpp
    transitions/concepts.hpp
    transitions/continuity.hpp
    transitions/continuity_reflection.hpp
    transitions/factory.hpp
    transitions/nast.hpp
    transitions/smootherstep.hpp
    transitions/smootheststep.hpp
    transitions/smoothstep.hpp
    tuple.hpp
    variant.hpp
)

# files compiled in both user mode and the kernel
set(shared_lib_kernel_files
    algorithm.hpp
    bitwise_enum.hpp
    curve_format.hpp
    kernel/abi.h
    kernel/control/abi.h
    kernel/control/prepared_configuration.cpp
    kernel/control/prepared_configuration.h
    kernel/control/prepared_configuration.hpp
    kernel/control/ioctl.h
    kernel/input/abi.h
    kernel/input/input_value_array_adapter.cpp
    kernel/input/input_value_array_adapter.hpp
    kernel/pipeline/abi.cpp
    kernel/pipeline/abi.h
    kernel/pipeline/pipeline.cpp
    kernel/pipeline/pipeline.h
    lib.hpp
    math/abs.hpp
    math/cmp.hpp
    math/division/concepts.hpp
    math/division/divider.hpp
    math/division/hardware_divider.hpp
    math/division/io.hpp
    math/division/qr_pair.hpp
    math/division/shifted_int_divider.hpp
    math/division/wide_divider.hpp
    math/fixed/exp2_neg_m1.cpp
    math/fixed/exp2_neg_m1.hpp
    math/fixed/exp2.hpp
    math/fixed/fixed.hpp
    math/fixed/fma.hpp
    math/fixed/rsqrt.hpp
    math/fixed/uabs.hpp
    math/int_traits.hpp
    math/integer.hpp
    math/inverse.hpp
    math/limits.hpp
    math/linear.hpp
    math/rounding_mode.hpp
    math/saturate_cast.hpp
    math/scalar_traits.hpp
    math/shifter.hpp
    pipeline.hpp
    pipeline/configuration/committer.hpp
    pipeline/configuration/candidate.hpp
    pipeline/configuration/transaction.hpp
    pipeline/filters/half_life_ema.hpp
    pipeline/input_frame.hpp
    pipeline/orchestrator.hpp
    pipeline/output_transform.hpp
    pipeline/relative_report.hpp
    pipeline/report_timer.hpp
    pipeline/residual_accumulator.hpp
    pipeline/status.hpp
    pipeline/validator.hpp
    pipeline/velocity.hpp
    prefetcher.hpp
    ranges.hpp
    spline/horner_bounds.hpp
    spline/pipeline_config.hpp
    spline/segment_locator.hpp
    spline/segment.hpp
    spline/spline.hpp
    spline/tangent_extension.hpp
    spline/validator.hpp
    traits.hpp
)

# files in user-mode regression tests
set(regression_test_files
    algorithm_test.cpp
    bit_test.cpp
    bitwise_enum_test.cpp
    concepts_test.cpp
    curves/concepts_test.cpp
    curves/domain_test.cpp
    curves/evaluate_log_integration_test.cpp
    curves/test.hpp
    curves/traits_test.cpp
    curves/expm1/expm1_test.cpp
    curves/log_normal/log_normal_config_test.cpp
    curves/log_normal/log_normal_test.cpp
    curves/power_law/power_law_config_test.cpp
    curves/power_law/power_law_test.cpp
    curves/reversed_hyperbola/reversed_hyperbola_test.cpp
    curves/saturating_ramp/saturating_ramp_config_test.cpp
    curves/saturating_ramp/saturating_ramp_test.cpp
    curves/smooth_gain/smooth_gain_config_test.cpp
    curves/smooth_gain/smooth_gain_test.cpp
    curves/synchronous/synchronous_config_test.cpp
    curves/synchronous/synchronous_test.cpp
    diagnostic_exception_test.cpp
    diagnostic_list_test.cpp
    i18n_test.cpp
    io/unique_fd_integration_test.cpp
    io/unique_fd_test.cpp
    kernel/control/prepared_configuration_test.cpp
    kernel/input/pipeline_decision_test.cpp
    kernel/input/input_value_array_adapter_test.cpp
    kernel/pipeline/pipeline_test.cpp
    math/abs_test.cpp
    math/arg_min_max_test.cpp
    math/cmp_test.cpp
    math/compensated_accumulator_test.cpp
    math/complex_test.cpp
    math/complex_traits_test.cpp
    math/conjugate_quantizer_test.cpp
    math/division/concepts_test.cpp
    math/division/divider_test.cpp
    math/division/hardware_divider_test.cpp
    math/division/io_test.cpp
    math/division/shifted_int_divider_test.cpp
    math/division/wide_divider_test.cpp
    math/elementwise_max_test.cpp
    math/error_metrics_test.cpp
    math/fixed/exp2_neg_m1_test.cpp
    math/fixed/fixed_limits_test.cpp
    math/fixed/fixed_test.cpp
    math/fixed/float_conversions_test.cpp
    math/fixed/fma_test.cpp
    math/fixed/quantizer_test.cpp
    math/fixed/rsqrt_test.cpp
    math/fixed/uabs_test.cpp
    math/float_extraction_test.cpp
    math/float_limits_test.cpp
    math/int_traits_test.cpp
    math/integer_test.cpp
    math/inverse_test.cpp
    math/io_test.cpp
    math/jet/test/jet.cpp
    math/jet/test/nested_jet.cpp
    math/lambert_test.cpp
    math/limits_test.cpp
    math/linear_test.cpp
    math/polynomial_test.cpp
    math/rounding_mode_test.cpp
    math/saturate_cast_test.cpp
    math/scalar_traits_test.cpp
    math/shifter_test.cpp
    math/stats_test.cpp
    model/authored_curve_test.cpp
    model/config_store_integration_test.cpp
    model/config_test.cpp
    model/construction/authored_curve_builder_integration_test.cpp
    model/construction/authored_curve_builder_test.cpp
    model/construction/common_input_builder_integration_test.cpp
    model/construction/common_input_builder_test.cpp
    model/construction/common_output_builder_test.cpp
    model/construction/critical_point_builder_test.cpp
    model/construction/curve_admitter_test.cpp
    model/construction/interpreted_target_builder_test.cpp
    overloaded_test.cpp
    pipeline/configuration/compiler_gain_accuracy_integration_test.cpp
    pipeline/configuration/compiler_test.cpp
    pipeline/configuration/committer_test.cpp
    pipeline/configuration/construction/authored_validator_test.cpp
    pipeline/configuration/construction/compiler_test.cpp
    pipeline/configuration/construction/config_builder_test.cpp
    pipeline/configuration/construction/critical_point_builder_integration_test.cpp
    pipeline/configuration/construction/gain_compiler_evaluation_integration_test.cpp
    pipeline/configuration/construction/gain_compiler_integration_test.cpp
    pipeline/configuration/construction/gain_compiler_test.cpp
    pipeline/configuration/construction/gain_fitter_test.cpp
    pipeline/configuration/construction/gain_quality_report_test.cpp
    pipeline/configuration/construction/onset_fade_integration_test.cpp
    pipeline/configuration/construction/output_transform_builder_test.cpp
    pipeline/configuration/construction/retained_interpreted_target_test.cpp
    pipeline/configuration/construction/retained_target_builder_test.cpp
    pipeline/configuration/retained_target_composition_integration_test.cpp
    pipeline/configuration/transaction_test.cpp
    pipeline/control/client_test.cpp
    pipeline/control/session_test.cpp
    pipeline/filters/half_life_ema_test.cpp
    pipeline/input_frame_test.cpp
    pipeline/orchestrator_test.cpp
    pipeline/output_transform_test.cpp
    pipeline/pipeline_integration_test.cpp
    pipeline/relative_report_test.cpp
    pipeline/report_timer_test.cpp
    pipeline/residual_accumulator_test.cpp
    pipeline/validator_test.cpp
    pipeline/velocity_test.cpp
    pipeline_test.cpp
    prefetcher_test.cpp
    priority_queue_test.cpp
    quadrature/adaptive_argument_error_test.cpp
    quadrature/adaptive_error_test.cpp
    quadrature/antiderivative_cache_error_test.cpp
    quadrature/antiderivative_cache_test.cpp
    quadrature/antiderivative_error_test.cpp
    quadrature/antiderivative_test.cpp
    quadrature/construction/adaptive_integrator_test.cpp
    quadrature/construction/antiderivative_cache_builder_test.cpp
    quadrature/construction/assessable_interval_test.cpp
    quadrature/construction/barycentric_interpolant_test.cpp
    quadrature/construction/bisector_test.cpp
    quadrature/construction/construction_test.cpp
    quadrature/construction/evaluation_noise_allowance_test.cpp
    quadrature/construction/gap_audit_test.cpp
    quadrature/construction/origin_allowance_test.cpp
    quadrature/construction/parent_audit_test.cpp
    quadrature/construction/residual_audit_test.cpp
    quadrature/construction/residual_audit_integration_test.cpp
    quadrature/antiderivative_factory_test.cpp
    quadrature/construction/sampled_integral_test.cpp
    quadrature/construction/stack_seeder_test.cpp
    quadrature/construction/subdivider_test.cpp
    quadrature/integral_test.cpp
    quadrature/narrow_interval_integration_test.cpp
    quadrature/partition_test.cpp
    quadrature/rule_error_test.cpp
    quadrature/rules_test.cpp
    ranges_test.cpp
    reflection/constraints_test.cpp
    reflection/enum_test.cpp
    reflection/param_test.cpp
    sequential_enum_name_map_test.cpp
    serialization/deserializer_test.cpp
    serialization/reader_test.cpp
    serialization/serializer_test.cpp
    serialization/toml/archive_test.cpp
    serialization/toml/concepts_test.cpp
    serialization/toml/error_reporting_test.cpp
    serialization/toml/reader_adapter_test.cpp
    serialization/toml/unread_settings_test.cpp
    serialization/toml/writer_adapter_test.cpp
    serialization/writer_test.cpp
    shaping/critical_point_error_test.cpp
    shaping/curve_evaluator_test.cpp
    shaping/domain_warp_curve_integration_test.cpp
    shaping/domain_warp_curve_test.cpp
    shaping/input_affine_curve_integration_test.cpp
    shaping/input_affine_curve_test.cpp
    shaping/limited_curve_integration_test.cpp
    shaping/limited_curve_test.cpp
    shaping/onset_fade_curve_integration_test.cpp
    shaping/onset_fade_curve_test.cpp
    shaping/output_positioned_curve_test.cpp
    shaping/output_scaled_curve_test.cpp
    shaping/output_validated_curve_test.cpp
    shaping/shaped_curve_test.cpp
    shaping/transforms/domain_warp_test.cpp
    shaping/transforms/input_affine_test.cpp
    shaping/transforms/limiter_test.cpp
    shaping/transforms/limiter_transition_integration_test.cpp
    shaping/transforms/onset_fade_test.cpp
    shaping/transforms/output_position_test.cpp
    shaping/transforms/output_scale_test.cpp
    spline/construction/residual_error_test.cpp
    spline/construction/segment_polynomial_error_test.cpp
    spline/construction/spline_partition_test.cpp
    spline/construction/spline_tolerance_error_test.cpp
    spline/construction/segment/amr/approximant_test.cpp
    spline/construction/segment/amr/approximation_assessor_test.cpp
    spline/construction/segment/amr/bisection_test.cpp
    spline/construction/segment/amr/error_metric_test.cpp
    spline/construction/segment/amr/final_endpoint_acceptance_test.cpp
    spline/construction/segment/amr/interval_integration_test.cpp
    spline/construction/segment/amr/interval_test.cpp
    spline/construction/segment/amr/node_generator_test.cpp
    spline/construction/segment/amr/residual_estimator_integration_test.cpp
    spline/construction/segment/amr/residual_estimator_test.cpp
    spline/construction/segment/amr/subdivision_geometry_test.cpp
    spline/construction/segment/amr/subdivision_test.cpp
    spline/construction/segment/amr/transfer_sample_test.cpp
    spline/construction/segment/field_packer_test.cpp
    spline/construction/segment/local_coordinate_test.cpp
    spline/construction/segment/right_gain_slope_calculator_test.cpp
    spline/construction/segment/segment_factory_test.cpp
    spline/construction/segment/segment_packer_test.cpp
    spline/construction/segment/coefficient_quantizer_test.cpp
    spline/construction/segment/coefficient_quantizer_integration_test.cpp
    spline/construction/segment/horner_candidate_test.cpp
    spline/construction/segment/horner_candidate_integration_test.cpp
    spline/construction/segment/horner_exponent_search_test.cpp
    spline/construction/segment/horner_exponent_search_integration_test.cpp
    spline/construction/segment/segment_quantizer_test.cpp
    spline/construction/segment/segment_quantizer_integration_test.cpp
    spline/construction/spline/amr/assembler_test.cpp
    spline/construction/spline/amr/refinement_pool_seeder_test.cpp
    spline/construction/spline/amr/refinement_report_test.cpp
    spline/construction/spline/amr/refiner_test.cpp
    spline/construction/spline/amr/seed/subdomain_factory_test.cpp
    spline/construction/spline/amr/spline_generator_test.cpp
    spline/construction/spline/amr/workspace_test.cpp
    spline/construction/spline/tangent_extender_test.cpp
    spline/construction/weight_functions/exponential_decay_test.cpp
    spline/construction/weight_functions/hyperbolic_decay_test.cpp
    spline/construction/weight_functions/uniform_test.cpp
    spline/default_spline_policy_test.cpp
    spline/horner_bounds_integration_test.cpp
    spline/horner_bounds_test.cpp
    spline/pipeline_config_test.cpp
    spline/segment_integration_test.cpp
    spline/segment_locator_test.cpp
    spline/segment_test.cpp
    spline/segment_validator_test.cpp
    spline/spline_factory_test.cpp
    spline/spline_integration_test.cpp
    spline/spline_test.cpp
    spline/tangent_extension_test.cpp
    spline/validator_test.cpp
    target/curve_target_error_test.cpp
    target/curve_target_test.cpp
    target/default_target_policy_test.cpp
    target/gain_tolerance_error_test.cpp
    target/trace_sampler_test.cpp
    test/accuracy/curve_accuracy_boundary_integration_test.cpp
    test/accuracy/curve_accuracy_boundary_test.cpp
    test/performance/latency_summary_test.cpp
    test/performance/stage_recorder_test.cpp
    traits_test.cpp
    transitions/concepts_test.cpp
    transitions/continuity_reflection_test.cpp
    transitions/factory_test.cpp
    transitions/nast_test.cpp
    transitions/polynomial_test.cpp
    tuple_test.cpp
    variant_test.cpp
)

# files in longer-running validation tests
set(validation_test_files
    math/fixed/rsqrt_validation_test.cpp
    math/stats_validation_test.cpp
)

#
# build options
#

# common build options
set(shared_lib_kernel_options
    $<$<NOT:$<BOOL:$<TARGET_PROPERTY:DISABLE_STRICT_ALIASING>>>:-fstrict-aliasing>
    $<$<NOT:$<BOOL:$<TARGET_PROPERTY:DISABLE_STRICT_ALIASING>>>:-Wstrict-aliasing=2>
)

# c++ options specific to lib
set(lib_cxx_options
    -ffp-contract=off
    -fsized-deallocation

    -Wdouble-promotion
    -Wfloat-conversion
)

# gnu-specific c++ options used by lib
set(gnu_lib_kernel_cxx_options
)

# clang-specific c++ options used by lib
set(clang_lib_kernel_cxx_options
    -Wno-exit-time-destructors
    -Wno-float-equal
    -Wno-global-constructors
)

# c++ options shared by lib and kernel
set(shared_lib_kernel_cxx_options
    -Wall
    -Werror
    -Wextra
    -Wswitch

    -Wno-old-style-cast
    -Wno-psabi
    -Wno-zero-as-null-pointer-constant
)

# gnu-specific c++ options shared by lib and kernel
set(shared_lib_kernel_cxx_options_gnu
    -fdiagnostics-color=always
    -fext-numeric-literals
    -ftemplate-backtrace-limit=1
    -Wno-changes-meaning
)

# clang-specific c++ options shared by lib and kernel
#
# This enables every warning, then opts out by name. Clang adds and renames warnings between releases, so some of these
# names are unknown to some supported versions.
set(shared_lib_kernel_cxx_options_clang
    -fcolor-diagnostics
    -fsafe-buffer-usage-suggestions
    -Weverything
    -Wno-unknown-warning-option
    -Wno-c++20-compat
    -Wno-c++23-compat
    -Wno-c++98-compat
    -Wno-c++98-compat-pedantic
    -Wno-c++2c-compat
    -Wno-c++2c-extensions
    -Wno-c99-extensions
    -Wno-ctad-maybe-unsupported
    -Wno-deprecated-copy-with-dtor
    -Wno-deprecated-copy-with-user-provided-dtor
    -Wno-disabled-macro-expansion
    -Wno-documentation
    -Wno-documentation-unknown-command
    -Wno-lifetime-safety-invalidation
    -Wno-lifetime-safety-suggestions
    -Wno-missing-noreturn
    -Wno-missing-prototypes
    -Wno-padded
    -Wno-reserved-macro-identifier
    -Wno-sign-conversion
    -Wno-shadow
    -Wno-shadow-field
    -Wno-shadow-field-in-constructor
    -Wno-switch-default
    -Wno-switch-enum
    -Wno-unneeded-member-function
    -Wno-unsafe-buffer-usage
    -Wno-unused-function
    -Wno-unused-member-function
    -Wno-unused-template
    -Wno-weak-vtables
)

#
# project definition
#

add_library(lib)
set_target_properties(lib
    PROPERTIES
        OUTPUT_NAME curves
        VERSION ${PROJECT_VERSION}
        SOVERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}"
)
target_sources(lib PRIVATE
    ${lib_files}
    ${shared_lib_kernel_files}
)
set_source_files_properties(pipeline/control/linux_io.cpp PROPERTIES
    COMPILE_DEFINITIONS "CRV_CONTROL_DEVICE_PATH=\"/dev/${project_name_dashes}\""
)
list(TRANSFORM shared_lib_kernel_files PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

# specify lib options
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(lib PUBLIC
        ${shared_lib_kernel_options}
        $<$<COMPILE_LANGUAGE:CXX>:
            ${lib_cxx_options}
            ${shared_lib_kernel_cxx_options}
        >
    )

    target_link_options(lib PUBLIC
        "LINKER:-z,relro"
        "LINKER:-z,now"
    )
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(lib PUBLIC
        $<$<COMPILE_LANGUAGE:CXX>:
            ${gnu_lib_kernel_cxx_options}
            ${shared_lib_kernel_cxx_options_gnu}
        >
    )
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(lib PUBLIC
        $<$<COMPILE_LANGUAGE:CXX>:
            ${clang_lib_kernel_cxx_options}
            ${shared_lib_kernel_cxx_options_clang}
        >
    )
endif()

target_include_directories(lib PUBLIC "$<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src>")
target_link_libraries(lib tomlplusplus::tomlplusplus)

option(ENABLE_ASAN "Enable AddressSanitizer (ASan) for debug builds." OFF)
if (ENABLE_ASAN)
    target_compile_options(lib PUBLIC -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(lib PUBLIC -fsanitize=address)
endif()

add_subdirectory(test)

if (BUILD_TESTING)
    add_executable(regression_tests)
    target_sources(regression_tests PRIVATE "${regression_test_files}")
    target_link_libraries(regression_tests PUBLIC
        lib
        testing
    )
    add_test(NAME regression_tests COMMAND regression_tests)
    set_tests_properties(regression_tests PROPERTIES LABELS regression)
    add_dependencies(build_tests regression_tests)

    add_executable(validation_tests)
    target_sources(validation_tests PRIVATE "${validation_test_files}")
    target_link_libraries(validation_tests PUBLIC
        lib
        testing
    )
    add_test(NAME validation_tests COMMAND validation_tests)
    set_tests_properties(validation_tests PROPERTIES LABELS validation)
    add_dependencies(build_tests validation_tests)
endif()

add_subdirectory(kernel)
add_subdirectory(ui)
