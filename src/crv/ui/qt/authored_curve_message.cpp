// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_curve_message.hpp"
#include <crv/i18n.hpp>
#include <utility>
#include <variant>

namespace crv::qt {
namespace {

using namespace model::curves;

auto message(authored_parameter_error_t const& error) -> std::string
{
    return CRV_TR_C("AuthoredCurve", "Curve parameter {} is outside the supported range.", error.parameter);
}

auto message(synchronous_error_t error) -> std::string
{
    using enum synchronous_error_t;
    switch (error)
    {
        case motivity_not_finite:
        case motivity_below_one:
            return CRV_TR_C("AuthoredCurve", "Synchronous motivity must be finite and at least 1.");
        case gamma_not_finite:
        case gamma_not_positive: return CRV_TR_C("AuthoredCurve", "Synchronous gamma must be finite and positive.");
        case smooth_not_finite:
        case smooth_not_positive: return CRV_TR_C("AuthoredCurve", "Synchronous smooth must be finite and positive.");
        case sync_speed_not_finite:
        case sync_speed_not_positive:
            return CRV_TR_C("AuthoredCurve", "Synchronous sync_speed must be finite and positive.");
        case derived_parameter_not_finite:
            return CRV_TR_C("AuthoredCurve", "The synchronous parameters do not define a valid curve.");
    }
    std::unreachable();
}

auto message(log_normal_error_t error) -> std::string
{
    using enum log_normal_error_t;
    switch (error)
    {
        case baseline_not_finite:
        case baseline_negative: return CRV_TR_C("AuthoredCurve", "Log-normal baseline must be finite and nonnegative.");
        case limit_not_finite:
        case limit_not_above_baseline:
            return CRV_TR_C("AuthoredCurve", "Log-normal limit must be finite and above the baseline.");

        // these are solved for rather than authored, so naming them would not help
        case mu_not_finite:
        case sigma_not_finite:
        case sigma_not_positive:
        case transition_rate_not_finite:
        case transition_rate_not_positive:
            return CRV_TR_C("AuthoredCurve", "The log-normal parameters do not define a valid curve.");
    }
    std::unreachable();
}

auto message(smooth_gain_error_t error) -> std::string
{
    using enum smooth_gain_error_t;
    switch (error)
    {
        case g_t_not_finite:
        case g_t_not_positive: return CRV_TR_C("AuthoredCurve", "Smooth gain g_t must be finite and positive.");
        case g_f_not_finite:
        case g_f_not_above_g_t: return CRV_TR_C("AuthoredCurve", "Smooth gain g_f must be finite and above g_t.");
        case v_50_not_finite:
        case v_50_not_positive: return CRV_TR_C("AuthoredCurve", "Smooth gain v_50 must be finite and positive.");
        case elasticity_not_finite:
        case elasticity_not_positive:
            return CRV_TR_C("AuthoredCurve", "Smooth gain elasticity must be finite and positive.");
        case hill_exponent_not_finite:
            return CRV_TR_C("AuthoredCurve", "Smooth gain g_t and g_f are too close together for this elasticity.");
        case hill_exponent_not_positive:
            return CRV_TR_C("AuthoredCurve", "Smooth gain g_t and g_f are too far apart for this elasticity.");
    }
    std::unreachable();
}

auto message(saturating_ramp_error_t error) -> std::string
{
    using enum saturating_ramp_error_t;
    switch (error)
    {
        case baseline_not_finite:
        case baseline_negative:
            return CRV_TR_C("AuthoredCurve", "Saturating ramp baseline must be finite and nonnegative.");
        case limit_not_finite:
        case limit_not_above_baseline:
            return CRV_TR_C("AuthoredCurve", "Saturating ramp limit must be finite and above the baseline.");
        case slope_not_finite:
        case slope_not_positive: return CRV_TR_C("AuthoredCurve", "Saturating ramp slope must be finite and positive.");
        case sharpness_not_finite:
        case sharpness_not_positive:
            return CRV_TR_C("AuthoredCurve", "Saturating ramp sharpness must be finite and positive.");
        case profile_invalid: return CRV_TR_C("AuthoredCurve", "The selected saturating ramp profile is invalid.");
    }
    std::unreachable();
}

} // namespace

auto authored_curve_error_message(model::authored_curve_error_t const& error) -> std::string
{
    return std::visit([](auto const& detail) { return message(detail); }, error);
}

} // namespace crv::qt
