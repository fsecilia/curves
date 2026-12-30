// SPDX-License-Identifier: MIT

/// \file
/// \brief authored configuration of saturating_ramp_t
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/curve_interpretation.hpp>
#include <crv/model/curves/saturating_ramp.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/reflection/param.hpp>
#include <crv/sequential_enum_name_map.hpp>
#include <concepts>
#include <utility>

namespace crv::model::curves {

/// authored parameters of saturating_ramp_t
///
/// The sharpness range is a design choice, not a numerical limit. Below 1/8, the curve bends so early that it
/// stays far below its limit at every useful speed. At 16, the knee is already within 3% of a hard corner, and
/// a steep ramp much sharper than that is narrower than the runtime spline can resolve.
struct saturating_ramp_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = saturating_ramp_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::sensitivity;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> baseline{"baseline", 1.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> limit{"limit", 1.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> slope{"slope", 0.1};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1.0 / 8, 16.0>> sharpness{"sharpness", 1.0};
    reflection::param_t<saturating_ramp_profile_t> profile{"profile", saturating_ramp_profile_t::exponential};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.baseline.reflect(inspector);
        self.limit.reflect(inspector);
        self.slope.reflect(inspector);
        self.sharpness.reflect(inspector);
        self.profile.reflect(inspector);

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(saturating_ramp_config_t const&) const noexcept -> bool = default;
};

/// converts from frontend config to implementation params
///
/// Saturating ramp exposes its mathematical parameters directly, so this is a passthrough.
template <std::floating_point real_t>
constexpr auto to_params(saturating_ramp_config_t const& config) -> saturating_ramp_params_t<real_t>
{
    return {
        .baseline = static_cast<real_t>(config.baseline.value()),
        .limit = static_cast<real_t>(config.limit.value()),
        .slope = static_cast<real_t>(config.slope.value()),
        .sharpness = static_cast<real_t>(config.sharpness.value()),
        .profile = config.profile.value(),
    };
}

} // namespace crv::model::curves

namespace crv::reflection {

/// exposes saturating ramp profiles through generic config reflection
template <> struct enum_t<model::curves::saturating_ramp_profile_t>
{
    static constexpr auto map
        = sequential_enum_name_map<model::curves::saturating_ramp_profile_t>("arctan", "tanh", "exponential");
};

} // namespace crv::reflection
