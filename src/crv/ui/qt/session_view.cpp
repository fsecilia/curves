// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_view.hpp"
#include <crv/i18n.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/shaping/critical_point_error.hpp>
#include <crv/overloaded.hpp>
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/pipeline/validator.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/spline/construction/curve_target_error.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/ui/qt/curve_evaluation_message.hpp>
#include <cassert>
#include <format>
#include <string>
#include <system_error>
#include <utility>
#include <variant>

namespace crv::qt {
namespace {

using compiler_error_t = pipeline::configuration::compiler_t::error_t;
using authored_error_t = std::variant_alternative_t<0, compiler_error_t>;
using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
using runtime_error_t = std::variant_alternative_t<2, compiler_error_t>;
using shaping_error_t = std::variant_alternative_t<0, gain_error_t::detail_t>;
using sensitivity_error_t = std::variant_alternative_t<1, gain_error_t::detail_t>;
using spline_error_t = std::variant_alternative_t<2, gain_error_t::detail_t>;
using critical_point_error_t = std::variant_alternative_t<3, gain_error_t::detail_t>;
using evaluation_error_t = std::variant_alternative_t<4, gain_error_t::detail_t>;
using partition_error_t = std::variant_alternative_t<5, gain_error_t::detail_t>;
using rule_error_t = std::variant_alternative_t<6, gain_error_t::detail_t>;
using adaptive_error_t = std::variant_alternative_t<7, gain_error_t::detail_t>;
using cache_error_t = std::variant_alternative_t<8, gain_error_t::detail_t>;
using antiderivative_error_t = std::variant_alternative_t<9, gain_error_t::detail_t>;
using target_error_t = std::variant_alternative_t<10, gain_error_t::detail_t>;
using polynomial_error_t = std::variant_alternative_t<11, gain_error_t::detail_t>;
using residual_error_t = std::variant_alternative_t<12, gain_error_t::detail_t>;

static auto authored_error_message(authored_error_t const& result) -> QString
{
    using error_t = pipeline::configuration::construction::authored_validation_error_t;
    switch (result.error)
    {
        case error_t::none: break;
        case error_t::dpi: return QString::fromStdString(CRV_TR("Device DPI must be greater than zero."));
        case error_t::output_dpi:
            return QString::fromStdString(CRV_TR("Output DPI is outside the supported range for this device DPI."));
        case error_t::rotation:
            return QString::fromStdString(CRV_TR("Device rotation is outside the supported range."));
        case error_t::anisotropy:
            return QString::fromStdString(CRV_TR("Profile anisotropy is outside the supported range."));
        case error_t::filter_half_life:
            return QString::fromStdString(CRV_TR("Filter half-life is outside the supported range."));
        case error_t::filter_half_life_underflow:
            return QString::fromStdString(CRV_TR("Filter half-life is too small to represent at runtime."));
        case error_t::curve_id: return QString::fromStdString(CRV_TR("The selected curve is invalid."));
        case error_t::curve_interpretation:
            return QString::fromStdString(CRV_TR("The selected curve interpretation is invalid."));
        case error_t::unsupported_shaping:
            return QString::fromStdString(CRV_TR("The selected shaping configuration is not supported."));
        case error_t::output_scale:
            return QString::fromStdString(CRV_TR("Output scale is outside the supported range."));
        case error_t::positioning_mode:
            return QString::fromStdString(CRV_TR("The selected output positioning mode is invalid."));
        case error_t::positioning_height:
            return QString::fromStdString(CRV_TR("Output positioning height is outside the supported range."));
        case error_t::fixed_anchor_negative:
            return QString::fromStdString(CRV_TR("A fixed output anchor cannot be negative."));
        case error_t::synchronous_motivity:
            return QString::fromStdString(CRV_TR("Synchronous motivity is outside the supported range."));
        case error_t::synchronous_gamma:
            return QString::fromStdString(CRV_TR("Synchronous gamma is outside the supported range."));
        case error_t::synchronous_smooth:
            return QString::fromStdString(CRV_TR("Synchronous smoothing is outside the supported range."));
        case error_t::synchronous_sync_speed:
            return QString::fromStdString(CRV_TR("Synchronous sync speed is outside the supported range."));
        case error_t::log_normal_baseline:
            return QString::fromStdString(CRV_TR("Log-normal baseline gain is outside the supported range."));
        case error_t::log_normal_limit:
            return QString::fromStdString(CRV_TR("Log-normal limit gain is outside the supported range."));
        case error_t::log_normal_accel_peak:
            return QString::fromStdString(CRV_TR("Log-normal acceleration peak is outside the supported range."));
        case error_t::log_normal_max_accel:
            return QString::fromStdString(CRV_TR("Log-normal maximum acceleration is outside the supported range."));
        case error_t::log_normal_parameters:
            return QString::fromStdString(CRV_TR("The log-normal parameters do not define a valid curve."));
        case error_t::saturating_ramp_baseline:
            return QString::fromStdString(CRV_TR("Saturating ramp baseline is outside the supported range."));
        case error_t::saturating_ramp_limit:
            return QString::fromStdString(
                CRV_TR("Saturating ramp limit must be above the baseline and within the supported range."));
        case error_t::saturating_ramp_slope:
            return QString::fromStdString(CRV_TR("Saturating ramp slope is outside the supported range."));
        case error_t::saturating_ramp_sharpness:
            return QString::fromStdString(CRV_TR("Saturating ramp sharpness is outside the supported range."));
        case error_t::saturating_ramp_profile:
            return QString::fromStdString(CRV_TR("The selected saturating ramp profile is invalid."));
    }

    assert(false && "unexpected successful authored validation result in compiler error");
    return QString::fromStdString(CRV_TR("Authored configuration validation failed."));
}

static auto evaluation_error_message(evaluation_error_t const& error) -> QString
{
    using operation_t = shaping::curve_evaluation_operation_t;
    auto const reason = curve_evaluation_reason_message(error.reason);
    switch (error.operation)
    {
        case operation_t::evaluation:
            return QString::fromStdString(CRV_TR("Curve evaluation failed at input {}: {}", error.coordinate, reason));
        case operation_t::limiter:
            return QString::fromStdString(CRV_TR("Curve limiting failed at input {}: {}", error.coordinate, reason));
        case operation_t::output_validation:
            return QString::fromStdString(
                CRV_TR("The shaped curve is invalid at input {}: {}", error.coordinate, reason));
    }
    std::unreachable();
}

static auto critical_point_name(shaping::critical_point_origin_t origin) -> std::string
{
    using enum shaping::critical_point_origin_t;
    switch (origin)
    {
        case curve: return CRV_TR("Critical point");
        case nested: return CRV_TR("Nested critical point");
        case structural: return CRV_TR("Shaping critical point");
        case transformed: return CRV_TR("Transformed critical point");
    }
    std::unreachable();
}

static auto critical_point_error_message(critical_point_error_t const& error) -> QString
{
    using enum shaping::critical_point_error_reason_t;
    auto const name = critical_point_name(error.origin);
    switch (error.reason)
    {
        case nan: return QString::fromStdString(CRV_TR("{} at index {} is NaN.", name, error.index));
        case positive_infinity:
            return QString::fromStdString(CRV_TR("{} at index {} is positive infinity.", name, error.index));
        case negative_infinity:
            return QString::fromStdString(CRV_TR("{} at index {} is negative infinity.", name, error.index));
    }
    std::unreachable();
}

static auto partition_error_message(partition_error_t const& error) -> QString
{
    using enum quadrature::partition_error_reason_t;
    switch (error.reason)
    {
        case domain_end_not_finite:
        case domain_end_not_positive:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: domain end {} is invalid.", error.coordinate));
        case critical_point_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not integrate the sensitivity curve: critical point at index {} is not finite.", error.index));
        case critical_point_outside_domain:
            return QString::fromStdString(CRV_TR(
                "Could not integrate the sensitivity curve: critical point {} at index {} is outside the domain.",
                error.coordinate, error.index));
        case critical_points_not_increasing:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: critical point {} at index {} is out of order.",
                    error.coordinate, error.index));
    }
    std::unreachable();
}

static auto rule_error_message(rule_error_t const& error) -> QString
{
    using enum quadrature::rule_error_reason_t;
    switch (error.reason)
    {
        case bound_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: interval [{}, {}] has a bound that is not finite.",
                    error.left, error.right));
        case width_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not integrate the sensitivity curve: interval [{}, {}] is too wide.", error.left, error.right));
        case half_width_underflow:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: interval [{}, {}] is too narrow.", error.left,
                    error.right));
        case result_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the result over [{}, {}] is not finite.", error.left,
                    error.right));
        case error_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the error estimate over [{}, {}] is not finite.",
                    error.left, error.right));
    }
    std::unreachable();
}

static auto adaptive_error_message(adaptive_error_t const& error) -> QString
{
    using enum quadrature::adaptive_error_reason_t;
    switch (error.reason)
    {
        case coarse_area_not_finite:
        case child_area_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the result over [{}, {}] is not finite.", error.left,
                    error.right));
        case child_error_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the error estimate over [{}, {}] is not finite.",
                    error.left, error.right));
        case child_error_negative:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the error estimate over [{}, {}] is negative.",
                    error.left, error.right));
        case area_sum_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not refine the sensitivity curve: the combined result over [{}, {}] is not finite.",
                    error.left, error.right));
        case error_sum_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not refine the sensitivity curve: the combined error estimate over [{}, {}] is not finite.",
                error.left, error.right));
        case area_difference_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not refine the sensitivity curve: the change in result over [{}, {}] is not finite.",
                    error.left, error.right));
        case no_interior_midpoint:
            return QString::fromStdString(
                CRV_TR("Could not refine the sensitivity curve: interval [{}, {}] is too narrow to check.", error.left,
                    error.right));
        case unresolved_parent_geometry:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: interval [{}, {}] is too narrow to sample reliably.",
                    error.left, error.right));
        case audit_samples_missing:
            return QString::fromStdString(
                CRV_TR("Could not audit the sensitivity curve: rule samples are missing over [{}, {}].", error.left,
                    error.right));
        case audit_sample_invalid:
            return QString::fromStdString(
                CRV_TR("Could not audit the sensitivity curve: an observation over [{}, {}] is invalid.", error.left,
                    error.right));
        case assessment_budget_exhausted:
            return QString::fromStdString(
                CRV_TR("Could not refine the sensitivity curve: the work limit was reached before interval [{}, {}].",
                    error.left, error.right));
    }
    std::unreachable();
}

static auto cache_error_message(cache_error_t const& error) -> QString
{
    using enum quadrature::antiderivative_cache_error_reason_t;
    switch (error.reason)
    {
        case boundary_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: interval [{}, {}] has a bound that is not finite.",
                    error.left, error.right));
        case boundary_not_increasing:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: interval [{}, {}] is out of order.", error.left,
                    error.right));
        case area_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the result over [{}, {}] is not finite.", error.left,
                    error.right));
        case error_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the error estimate over [{}, {}] is not finite.",
                    error.left, error.right));
        case error_negative:
            return QString::fromStdString(
                CRV_TR("Could not integrate the sensitivity curve: the error estimate over [{}, {}] is negative.",
                    error.left, error.right));
        case area_total_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not integrate the sensitivity curve: the total through input {} is not finite.", error.right));
        case error_total_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not integrate the sensitivity curve: the total error estimate through input {} is not finite.",
                error.right));
    }
    std::unreachable();
}

static auto antiderivative_error_message(antiderivative_error_t const& error) -> QString
{
    using enum quadrature::antiderivative_error_reason_t;
    switch (error.reason)
    {
        case coordinate_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not evaluate the integrated curve: input {} is not finite.", error.coordinate));
        case coordinate_outside_domain:
            return QString::fromStdString(
                CRV_TR("Could not evaluate the integrated curve: input {} is outside its domain.", error.coordinate));
        case input_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not evaluate the integrated curve: the input tangent at input {} is not finite.",
                    error.coordinate));
        case integral_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not evaluate the integrated curve: the total at input {} is not finite.", error.coordinate));
        case integrand_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not evaluate the integrated curve: the sensitivity at input {} is not finite.",
                    error.coordinate));
        case tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not evaluate the integrated curve: the derivative at input {} is not finite.",
                    error.coordinate));
        case prefix_mean_not_finite:
        case mean_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not evaluate the integrated curve: the mean at input {} is not finite.", error.coordinate));
    }
    std::unreachable();
}

static auto target_gain_error_message(target_error_t const& error) -> QString
{
    using enum spline::curve_target_error_reason_t;
    switch (error.reason)
    {
        case input_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the gain input tangent at input {} is not finite.",
                    error.coordinate));
        case primal_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not build the acceleration curve: the gain at input {} is not finite.", error.coordinate));
        case tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the gain derivative at input {} is not finite.",
                    error.coordinate));
        case coordinate_before_first_query:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the gain at input {} is before the first valid input.",
                    error.coordinate));
    }
    std::unreachable();
}

static auto target_transfer_error_message(target_error_t const& error) -> QString
{
    using enum spline::curve_target_error_reason_t;
    switch (error.reason)
    {
        case input_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the transfer input tangent at input {} is not finite.",
                    error.coordinate));
        case primal_not_finite:
            return QString::fromStdString(CRV_TR(
                "Could not build the acceleration curve: the transfer at input {} is not finite.", error.coordinate));
        case tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the transfer derivative at input {} is not finite.",
                    error.coordinate));
        case coordinate_before_first_query:
            return QString::fromStdString(CRV_TR(
                "Could not build the acceleration curve: the transfer at input {} is before the first valid input.",
                error.coordinate));
    }
    std::unreachable();
}

static auto target_error_message(target_error_t const& error) -> QString
{
    using enum spline::curve_target_operation_t;
    switch (error.operation)
    {
        case gain:
        case gain_jet: return target_gain_error_message(error);
        case transfer:
        case transfer_jet: return target_transfer_error_message(error);
    }
    std::unreachable();
}

// reports the interval as scalars, then as raw fixed values in case narrow endpoints round to the same scalar
static auto polynomial_error_message(polynomial_error_t const& error) -> QString
{
    auto const left = from_fixed<polynomial_error_t::scalar_t>(error.left);
    auto const right = from_fixed<polynomial_error_t::scalar_t>(error.right);

    using enum spline::segment_polynomial_error_reason_t;
    switch (error.reason)
    {
        case left_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the scaled transfer slope at the start of the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case right_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the scaled transfer slope at the end of the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case normalized_coefficient_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the degree {} normalized coefficient on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    error.degree.value(), left, right, error.left.value, error.right.value));
        case local_coefficient_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the degree {} local coefficient on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    error.degree.value(), left, right, error.left.value, error.right.value));
    }
    std::unreachable();
}

// reports coordinates as scalars, then as raw fixed values in case nearby coordinates round to the same scalar
static auto residual_error_message(residual_error_t const& error) -> QString
{
    using scalar_t = residual_error_t::scalar_t;
    auto const left = from_fixed<scalar_t>(error.left);
    auto const right = from_fixed<scalar_t>(error.right);
    auto const sample = [&] { return from_fixed<scalar_t>(error.sample.value()); };
    auto const sample_raw = [&] { return error.sample.value().value; };

    using enum spline::residual_error_reason_t;
    switch (error.reason)
    {
        case standard_node_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the relative sample position {} on the "
                       "interval from {} to {} (raw {} to {}) is not strictly between 0 and 1.",
                    error.value, left, right, error.left.value, error.right.value));
        case approximation_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the approximated gain at input {} (raw {}) "
                       "on the interval from {} to {} (raw {} to {}) is not finite.",
                    sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case metric_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the gain error {} at input {} (raw {}) on "
                       "the interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case weight_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the error weight {} at input {} (raw {}) "
                       "on the interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case weighted_error_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the weighted gain error on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case published_metric_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured gain error {} on the interval "
                       "from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
        case published_weighted_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured weighted gain error {} on the "
                       "interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
        case published_scale_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured gain scale {} on the interval "
                       "from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
    }
    std::unreachable();
}

static auto gain_error_message(gain_error_t const& error) -> QString
{
    return std::visit(
        overloaded_t{
            [](shaping_error_t const& detail) {
                using error_t = shaping::construction::common_output_error_t;
                switch (detail)
                {
                    case error_t::output_scale_not_finite:
                        return QString::fromStdString(CRV_TR("Output scale is not finite."));
                    case error_t::positioning_height_not_finite:
                        return QString::fromStdString(CRV_TR("Output positioning height is not finite."));
                    case error_t::positioning_mode_invalid:
                        return QString::fromStdString(CRV_TR("The output positioning mode is invalid."));
                    case error_t::fixed_anchor_negative:
                        return QString::fromStdString(CRV_TR("A fixed output anchor cannot be negative."));
                    case error_t::origin_outside_domain:
                        return QString::fromStdString(
                            CRV_TR("The curve is not defined at the start of the authored domain."));
                    case error_t::domain_end_outside_domain:
                        return QString::fromStdString(CRV_TR("The curve is not defined through the authored domain."));
                    case error_t::scaled_origin_not_representable:
                        return QString::fromStdString(
                            CRV_TR("The scaled curve is not representable at the start of the authored domain."));
                    case error_t::scaled_domain_end_not_representable:
                        return QString::fromStdString(
                            CRV_TR("The scaled curve is not representable through the authored domain."));
                    case error_t::positioned_origin_negative:
                        return QString::fromStdString(
                            CRV_TR("Output positioning makes authored sensitivity negative."));
                }
                assert(false && "unexpected common output construction failure");
                return QString::fromStdString(CRV_TR("Could not apply common output shaping."));
            },
            [](sensitivity_error_t const& detail) {
                return QString::fromStdString(
                    CRV_TR("Could not refine the sensitivity curve accurately enough (error {}, limit {}).",
                        detail.achieved_error, detail.max_error));
            },
            [](critical_point_error_t const& detail) { return critical_point_error_message(detail); },
            [](evaluation_error_t const& detail) { return evaluation_error_message(detail); },
            [](partition_error_t const& detail) { return partition_error_message(detail); },
            [](rule_error_t const& detail) { return rule_error_message(detail); },
            [](adaptive_error_t const& detail) { return adaptive_error_message(detail); },
            [](cache_error_t const& detail) { return cache_error_message(detail); },
            [](antiderivative_error_t const& detail) { return antiderivative_error_message(detail); },
            [](target_error_t const& detail) { return target_error_message(detail); },
            [](polynomial_error_t const& detail) { return polynomial_error_message(detail); },
            [](residual_error_t const& detail) { return residual_error_message(detail); },
            [](spline_error_t const& detail) {
                using reason_t = spline::spline_construction_error_reason_t;
                switch (detail.reason)
                {
                    case reason_t::invalid_seed_partition:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: a critical point is out of order or out of range."));
                    case reason_t::segment_budget_exhausted:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: segment budget exhausted."));
                    case reason_t::minimum_interval_width:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: minimum interval width reached."));
                    case reason_t::gain_anchor_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: a gain anchor is not representable."));
                    case reason_t::segment_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: no safe segment encoding was found."));
                    case reason_t::locator_not_representable:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: the segment locator is not representable."));
                    case reason_t::tangent_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: the final tangent is not representable."));
                    case reason_t::final_gain_decreasing:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: gain is falling at the end of the domain."));
                }
                assert(false && "unexpected spline construction failure");
                return QString::fromStdString(CRV_TR("Could not build the acceleration curve."));
            },
        },
        error.detail);
}

static auto runtime_error_message(runtime_error_t const& result) -> QString
{
    using error_t = pipeline::runtime_config_validation_error_t;
    switch (result.error)
    {
        case error_t::none: break;
        case error_t::velocity_scale:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived velocity scale."));
        case error_t::output_scale:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived output scale."));
        case error_t::half_life:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived filter half-life."));
        case error_t::output_transform_rotation_component:
            return QString::fromStdString(CRV_TR("Runtime validation rejected an output rotation component."));
        case error_t::output_transform_anisotropy_component:
            return QString::fromStdString(CRV_TR("Runtime validation rejected an output anisotropy component."));
        case error_t::output_transform_rotation_norm:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output rotation norm."));
        case error_t::output_transform_anisotropy_norm:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output anisotropy norm."));
        case error_t::output_transform_orthogonality:
            return QString::fromStdString(CRV_TR("Runtime validation rejected output-transform orthogonality."));
        case error_t::output_transform_determinant:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output-transform determinant."));
        case error_t::spline_locator:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the acceleration-curve locator."));
        case error_t::spline_segment:
            return QString::fromStdString(
                CRV_TR("Runtime validation rejected acceleration-curve segment {}.", result.segment_index));
        case error_t::spline_tangent:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the acceleration-curve tangent."));
        case error_t::spline_tangent_anchor:
            return QString::fromStdString(
                CRV_TR("Runtime validation rejected tangent anchor segment {}.", result.segment_index));
    }

    assert(false && "unexpected successful runtime validation result in compiler error");
    return QString::fromStdString(CRV_TR("Runtime configuration validation failed."));
}

} // namespace

auto compiler_error_message(compiler_error_t const& error) -> QString
{
    return std::visit(overloaded_t{
                          [](authored_error_t const& detail) { return authored_error_message(detail); },
                          [](gain_error_t const& detail) { return gain_error_message(detail); },
                          [](runtime_error_t const& detail) { return runtime_error_message(detail); },
                      },
        error);
}

session_view_t::session_view_t(session_model_t model) noexcept : model_{std::move(model)}
{}

auto session_view_t::open() -> open_result_t
{
    auto session = pipeline::control::session_t::open();
    if (!session) return std::unexpected{std::move(session.error())};

    auto result = std::unique_ptr<session_view_t>{new session_view_t{session_model_t{std::move(*session)}}};
    result->refresh();
    return result;
}

auto session_view_t::control_error_message(pipeline::control::error_t const& error) -> QString
{
    using error_t = pipeline::control::error_code_t;
    auto message = QString{};
    switch (error.code)
    {
        case error_t::endpoint_open_failed:
            message = QString::fromStdString(CRV_TR("Could not open the Curves control endpoint."));
            break;
        case error_t::enumeration_failed:
            message = QString::fromStdString(CRV_TR("Could not enumerate live Curves devices."));
            break;
        case error_t::attachment_unavailable:
            message = QString::fromStdString(CRV_TR("The selected live device is no longer available."));
            break;
        case error_t::apply_rejected:
            message = QString::fromStdString(CRV_TR("The kernel rejected the runtime configuration."));
            break;
        case error_t::apply_failed:
            message = QString::fromStdString(CRV_TR("Could not apply the runtime configuration."));
            break;
        case error_t::bypass_unsupported:
            message = QString::fromStdString(
                CRV_TR("The Curves driver does not support independent bypass. Update the driver."));
            break;
        case error_t::bypass_failed:
            message = QString::fromStdString(CRV_TR("Could not disable acceleration for the selected device."));
            break;
    }

    if (error.native_error != 0)
    {
        auto const native_message
            = std::error_code{static_cast<int>(error.native_error), std::generic_category()}.message();
        message += QString::fromStdString(CRV_TR("\nerrno {}: {}", error.native_error, native_message));
    }
    return message;
}

auto session_view_t::attachment_labels() const -> QStringList
{
    auto result = QStringList{};
    result.reserve(static_cast<qsizetype>(model_.attachments().size()));
    for (auto const& attachment : model_.attachments())
    {
        result.append(QString::fromStdString(
            std::format("{} — {:04x}:{:04x}", attachment.sysname, attachment.vendor, attachment.product)));
    }
    return result;
}

auto session_view_t::selected_attachment_index() const noexcept -> int
{
    return static_cast<int>(model_.selected_attachment_index());
}

auto session_view_t::has_selected_attachment() const noexcept -> bool
{
    return model_.has_selected_attachment();
}

auto session_view_t::refresh_model() -> std::optional<pipeline::control::error_t>
{
    auto const result = model_.refresh();
    if (!result) return result.error();

    emit attachmentsChanged();
    emit selectedAttachmentChanged();
    return std::nullopt;
}

auto session_view_t::refresh() -> void
{
    if (auto const error = refresh_model())
    {
        show_error(control_error_message(*error));
        return;
    }

    if (model_.attachments().empty())
    {
        show_info(QString::fromStdString(CRV_TR("No live Curves devices are attached.")));
        return;
    }
    if (!model_.has_selected_attachment())
    {
        show_info(QString::fromStdString(CRV_TR("Select a live device to enable Apply and Disable.")));
        return;
    }
    set_status({});
}

auto session_view_t::selectAttachment(int index) -> void
{
    auto const previous = model_.selected_attachment_index();
    model_.set_selected_attachment_index(static_cast<int_t>(index));
    if (previous == model_.selected_attachment_index()) return;
    emit selectedAttachmentChanged();

    auto next = status_;
    next.change_attachment(model_.has_selected_attachment());
    set_status(std::move(next));
}

auto session_view_t::disable() -> bool
{
    if (!model_.has_selected_attachment())
    {
        show_error(QString::fromStdString(CRV_TR("Select a live device before disabling acceleration.")));
        return false;
    }

    auto const result = model_.bypass();
    if (!result)
    {
        present_control_error(result.error());
        return false;
    }

    show_info(QString::fromStdString(CRV_TR("Acceleration disabled for the selected device.")));
    return true;
}

auto session_view_t::apply(model::device_t const& device, model::profile_t const& profile) -> bool
{
    if (!model_.has_selected_attachment())
    {
        show_error(QString::fromStdString(CRV_TR("Select a live device before applying configuration.")));
        return false;
    }

    auto const result = model_.apply(device, profile);
    if (result)
    {
        auto next = status_;
        next.show_applied(*result);
        set_status(std::move(next));
        return true;
    }

    present_apply_error(result.error());
    return false;
}

auto session_view_t::present_apply_error(session_model_t::apply_result_t::error_type const& error) -> void
{
    std::visit(overloaded_t{
                   [&](compiler_error_t const& detail) { show_error(compiler_error_message(detail)); },
                   [&](pipeline::control::error_t const& detail) { present_control_error(detail); },
               },
        error);
}

// presents a control failure and invalidates a vanished attachment selection
auto session_view_t::present_control_error(pipeline::control::error_t const& error) -> void
{
    auto message = control_error_message(error);
    if (error.code == pipeline::control::error_code_t::attachment_unavailable)
    {
        auto const previous_selection = model_.selected_attachment_index();
        model_.clear_selected_attachment();
        if (previous_selection != model_.selected_attachment_index()) emit selectedAttachmentChanged();

        if (auto const refresh_error = refresh_model())
        {
            message += QString::fromStdString(CRV_TR("\n\nRefreshing the live device list also failed:\n"));
            message += control_error_message(*refresh_error);
        }
    }
    show_error(std::move(message));
}

auto session_view_t::report_saved() -> void
{
    auto next = status_;
    next.show_saved();
    set_status(std::move(next));
}

auto session_view_t::report_save_failure(QString const& detail) -> void
{
    auto next = status_;
    next.show_save_failure(detail);
    set_status(std::move(next));
}

auto session_view_t::set_status(session_status_t next) -> void
{
    if (status_ == next) return;
    status_ = std::move(next);
    emit statusChanged();
}

auto session_view_t::show_info(QString text) -> void
{
    auto next = status_;
    next.show_info(std::move(text));
    set_status(std::move(next));
}

auto session_view_t::show_error(QString text) -> void
{
    auto next = status_;
    next.show_error(std::move(text));
    set_status(std::move(next));
}

} // namespace crv::qt
