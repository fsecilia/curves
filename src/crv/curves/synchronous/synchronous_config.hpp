// SPDX-License-Identifier: MIT

/// \file
/// \brief authored configuration of synchronous_t
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <concepts>
#include <utility>

namespace crv::curves {

/// authored parameters of synchronous_t
struct synchronous_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = synchronous_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::sensitivity;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1.0, 1e3>> motivity{"motivity", 1.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> gamma{"gamma", 1.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1.0 / 16, 1.0>> smooth{"smooth", 0.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> sync_speed{"sync_speed", 5.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.motivity.reflect(inspector);
        self.gamma.reflect(inspector);
        self.smooth.reflect(inspector);
        self.sync_speed.reflect(inspector);

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(synchronous_config_t const&) const noexcept -> bool = default;
};

/// converts from frontend config to implementation params
///
/// Synchronous only has one parameterization, so this is a passthrough.
template <std::floating_point real_t>
constexpr auto to_params(synchronous_config_t const& config) -> synchronous_params_t<real_t>
{
    return {
        .motivity = static_cast<real_t>(config.motivity.value()),
        .gamma = static_cast<real_t>(config.gamma.value()),
        .smooth = static_cast<real_t>(config.smooth.value()),
        .sync_speed = static_cast<real_t>(config.sync_speed.value()),
    };
}

} // namespace crv::curves
