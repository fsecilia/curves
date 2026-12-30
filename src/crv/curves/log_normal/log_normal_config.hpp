// SPDX-License-Identifier: MIT

/// \file
/// \brief authored configuration of log_normal_t
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/authored_parameter.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/curves/log_normal/log_normal.hpp>
#include <crv/math/lambert.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <cmath>
#include <concepts>
#include <expected>
#include <numbers>
#include <utility>
#include <variant>

namespace crv::curves {

/// authored parameters of log_normal_t
struct log_normal_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = log_normal_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::sensitivity;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> baseline{"baseline", 2.0 / 3.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> limit{"limit", 1.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> accel_peak{"accel_peak", 5.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> max_accel{"max_accel", 0.2};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.baseline.reflect(inspector);
        self.limit.reflect(inspector);
        self.accel_peak.reflect(inspector);
        self.max_accel.reflect(inspector);

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(log_normal_config_t const&) const noexcept -> bool = default;
};

/// reason that a log_normal_config_t cannot be converted
using log_normal_conversion_error_t = std::variant<authored_parameter_error_t, log_normal_error_t>;

/// converts from frontend config to implementation params
///
/// This function solves (mu, sigma) from (acceleration_peak, maximum_acceleration):
///
///     argmax f' = exp(mu - sigma^2) => mu = log(acceleration_peak) + sigma^2
///     f'(acceleration_peak) = delta*exp(-sigma^2/2)/(acceleration_peak*sigma*sqrt(2*pi)) = maximum_acceleration
///
/// With u = log(x), f' maximizes -(u - mu)^2/(2*sigma^2) - u, giving u* = mu - sigma^2.
///
/// The solution exists only for a positive rise, acceleration_peak, and maximum_acceleration, so those are checked
/// first. The authored ranges include 0 for both accelerations. The solution itself can still be out of range, which
/// the curve checks.
template <std::floating_point real_t>
constexpr auto to_params(log_normal_config_t const& config)
    -> std::expected<log_normal_params_t<real_t>, log_normal_conversion_error_t>
{
    using std::numbers::pi_v;

    auto const acceleration_peak = static_cast<real_t>(config.accel_peak.value());
    auto const maximum_acceleration = static_cast<real_t>(config.max_accel.value());
    auto const baseline = static_cast<real_t>(config.baseline.value());
    auto const limit = static_cast<real_t>(config.limit.value());

    if (auto const error = find_log_normal_endpoint_error(baseline, limit))
    {
        return std::unexpected{log_normal_conversion_error_t{*error}};
    }
    if (!(acceleration_peak > 0))
    {
        return std::unexpected{log_normal_conversion_error_t{authored_parameter_error_t{config.accel_peak.name()}}};
    }
    if (!(maximum_acceleration > 0))
    {
        return std::unexpected{log_normal_conversion_error_t{authored_parameter_error_t{config.max_accel.name()}}};
    }

    real_t const scale = limit - baseline;
    real_t const normalized_slope
        = (maximum_acceleration * acceleration_peak * std::sqrt(real_t{2} * pi_v<real_t>)) / scale;
    real_t const lambert_input = real_t{1} / (normalized_slope * normalized_slope);

    real_t const normal_variance = lambert_w0(lambert_input);

    return log_normal_params_t<real_t>{
        .baseline = baseline,
        .limit = limit,
        .mu = std::log(acceleration_peak) + normal_variance,
        .sigma = std::sqrt(normal_variance),
    };
}

} // namespace crv::curves
