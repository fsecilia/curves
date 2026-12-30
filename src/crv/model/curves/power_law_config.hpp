// SPDX-License-Identifier: MIT

/// \file
/// \brief authored configuration of power_law_t
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/limits.hpp>
#include <crv/model/curves/power_law.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <concepts>
#include <utility>

namespace crv::model::curves {

/// authored parameters of power_law_t
struct power_law_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = power_law_t<scalar_t>;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, max<float_t>()>> unit_speed{
        "unit_speed", 1.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, max<float_t>()>> power{"power", 1.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.unit_speed.reflect(inspector);
        self.power.reflect(inspector);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(power_law_config_t const&) const noexcept -> bool = default;
};

template <std::floating_point real_t>
constexpr auto to_params(power_law_config_t const& config) -> power_law_params_t<real_t>
{
    return {
        .unit_speed = static_cast<real_t>(config.unit_speed.value()),
        .power = static_cast<real_t>(config.power.value()),
    };
}

} // namespace crv::model::curves
