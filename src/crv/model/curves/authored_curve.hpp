// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve configuration to validated mathematical curve
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/curves/authored_parameter.hpp>
#include <crv/model/curves/curves.hpp>
#include <concepts>
#include <expected>
#include <utility>
#include <variant>

namespace crv::model::curves {

/// reason that an authored config does not produce a curve
///
/// An authored parameter can fail on its own. Otherwise, the error comes from the curve that rejected the params, and
/// its type identifies that curve. Every curve in curve_configs_t has an alternative here.
using authored_curve_error_t = std::variant<authored_parameter_error_t, synchronous_error_t, log_normal_error_t,
    smooth_gain_error_t, saturating_ramp_error_t>;

/// creates the concrete curve that a specific config authors
///
/// This is the only route from an authored config to a curve. It checks the authored constraints, converts the config
/// to the curve's own params, and lets the curve admit or reject them. The compiler and the preview share it, so they
/// accept the same configs for the same reasons.
template <std::floating_point t_scalar_t> struct authored_curve_factory_t
{
    using scalar_t = t_scalar_t;
    using error_t = authored_curve_error_t;

    template <typename config_t> using curve_t = config_t::template curve_t<scalar_t>;
    template <typename config_t> using result_t = std::expected<curve_t<config_t>, error_t>;

    template <typename config_t> [[nodiscard]] auto operator()(config_t const& config) const -> result_t<config_t>
    {
        if (auto const error = find_authored_parameter_error(config)) return std::unexpected{error_t{*error}};

        auto result = curve_t<config_t>::construct(to_params<scalar_t>(config));
        if (!result) return std::unexpected{error_t{result.error()}};
        return *std::move(result);
    }
};

} // namespace crv::model::curves
