// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "target_diagnostic_message.hpp"
#include <crv/i18n.hpp>
#include <crv/ui/qt/authored_curve_message.hpp>
#include <crv/ui/qt/curve_evaluation_message.hpp>
#include <cassert>
#include <string>
#include <utility>

namespace crv::qt {
namespace {

using scalar_t = target_scalar_t;
using admission_error_t = model::construction::curve_admission_error_t;
using common_input_error_t = model::construction::common_input_error_t;
using common_output_error_t = model::construction::common_output_error_t;
using critical_point_error_t = shaping::critical_point_error_t;
using evaluation_error_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;
using partition_error_t = quadrature::partition_error_t<scalar_t>;
using rule_error_t = quadrature::rule_error_t<scalar_t>;
using adaptive_error_t = quadrature::adaptive_error_t<scalar_t>;
using cache_error_t = quadrature::antiderivative_cache_error_t<scalar_t>;
using antiderivative_error_t = quadrature::antiderivative_error_t<scalar_t>;
using target_error_t = target::curve_target_error_t<scalar_t>;

auto critical_point_name(shaping::critical_point_origin_t origin) -> std::string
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

auto target_gain_error_message(target_error_t const& error) -> QString
{
    using enum target::curve_target_error_reason_t;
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

auto target_transfer_error_message(target_error_t const& error) -> QString
{
    using enum target::curve_target_error_reason_t;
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

} // namespace

auto target_diagnostic_message(model::authored_curve_error_t const& error) -> QString
{
    return QString::fromStdString(authored_curve_error_message(error));
}

auto target_diagnostic_message(admission_error_t error) -> QString
{
    using enum admission_error_t;
    switch (error)
    {
        case curve_id: return QString::fromStdString(CRV_TR("The selected curve is invalid."));
        case curve_interpretation:
            return QString::fromStdString(CRV_TR("The selected curve interpretation is invalid."));
        case offset_continuity: return QString::fromStdString(CRV_TR("The selected offset continuity is invalid."));
        case unsupported_shaping:
            return QString::fromStdString(CRV_TR("The selected shaping configuration is not supported."));
        case positioning_mode:
            return QString::fromStdString(CRV_TR("The selected output positioning mode is invalid."));
        case fixed_anchor_negative: return QString::fromStdString(CRV_TR("A fixed output anchor cannot be negative."));
    }
    std::unreachable();
}

auto target_diagnostic_message(common_input_error_t error) -> QString
{
    using enum common_input_error_t;
    switch (error)
    {
        case input_scale_not_finite: return QString::fromStdString(CRV_TR("Input scale is not finite."));
    }
    std::unreachable();
}

auto target_diagnostic_message(common_output_error_t error) -> QString
{
    using error_t = model::construction::common_output_error_t;
    switch (error)
    {
        case error_t::output_scale_not_finite: return QString::fromStdString(CRV_TR("Output scale is not finite."));
        case error_t::positioning_height_not_finite:
            return QString::fromStdString(CRV_TR("Output positioning height is not finite."));
        case error_t::positioning_mode_invalid:
            return QString::fromStdString(CRV_TR("The output positioning mode is invalid."));
        case error_t::fixed_anchor_negative:
            return QString::fromStdString(CRV_TR("A fixed output anchor cannot be negative."));
        case error_t::origin_outside_domain:
            return QString::fromStdString(CRV_TR("The curve is not defined at the start of the authored domain."));
        case error_t::domain_end_outside_domain:
            return QString::fromStdString(CRV_TR("The curve is not defined through the authored domain."));
        case error_t::scaled_origin_not_representable:
            return QString::fromStdString(
                CRV_TR("The scaled curve is not representable at the start of the authored domain."));
        case error_t::scaled_domain_end_not_representable:
            return QString::fromStdString(CRV_TR("The scaled curve is not representable through the authored domain."));
        case error_t::positioned_origin_negative:
            return QString::fromStdString(CRV_TR("Output positioning makes authored sensitivity negative."));
    }
    assert(false && "unexpected common output construction failure");
    return QString::fromStdString(CRV_TR("Could not apply common output shaping."));
}

auto target_diagnostic_message(evaluation_error_t const& error) -> QString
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

auto target_diagnostic_message(critical_point_error_t const& error) -> QString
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

auto target_diagnostic_message(partition_error_t const& error) -> QString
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

auto target_diagnostic_message(rule_error_t const& error) -> QString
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

auto target_diagnostic_message(adaptive_error_t const& error) -> QString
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
    }
    std::unreachable();
}

auto target_diagnostic_message(cache_error_t const& error) -> QString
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

auto target_diagnostic_message(antiderivative_error_t const& error) -> QString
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

auto target_diagnostic_message(target_error_t const& error) -> QString
{
    using enum target::curve_target_operation_t;
    switch (error.operation)
    {
        case gain:
        case gain_jet: return target_gain_error_message(error);
        case transfer:
        case transfer_jet: return target_transfer_error_message(error);
    }
    std::unreachable();
}

} // namespace crv::qt
