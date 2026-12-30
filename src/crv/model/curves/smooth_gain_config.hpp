// SPDX-License-Identifier: MIT

/// \file
/// \brief authored configuration of smooth_gain_t
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/curve_interpretation.hpp>
#include <crv/model/curves/smooth_gain.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <concepts>
#include <utility>

namespace crv::model::curves {

/// authored parameters of smooth_gain_t
struct smooth_gain_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = smooth_gain_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::gain;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> g_t{"g_t", 2.0 / 3.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> g_f{"g_f", 3.0 / 2.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> v_50{"v_50", 5.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> elasticity{"elasticity", 1.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.g_t.reflect(inspector);
        self.g_f.reflect(inspector);
        self.v_50.reflect(inspector);
        self.elasticity.reflect(inspector);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(smooth_gain_config_t const&) const noexcept -> bool = default;
};

/// converts from frontend config to implementation params
///
/// Smooth gain exposes its mathematical parameters directly, so this is a passthrough.
template <std::floating_point real_t>
constexpr auto to_params(smooth_gain_config_t const& config) -> smooth_gain_params_t<real_t>
{
    return {
        .g_t = static_cast<real_t>(config.g_t.value()),
        .g_f = static_cast<real_t>(config.g_f.value()),
        .v_50 = static_cast<real_t>(config.v_50.value()),
        .elasticity = static_cast<real_t>(config.elasticity.value()),
    };
}

} // namespace crv::model::curves
