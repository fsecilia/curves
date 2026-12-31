// SPDX-License-Identifier: MIT

/// \file
/// \brief validates authored device and profile values required for runtime construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline.hpp>

namespace crv::pipeline::configuration::construction {

enum class authored_validation_error_t : uint8_t
{
    none,
    dpi,
    output_dpi,
    filter_half_life_underflow,
};

struct authored_validation_result_t
{
    authored_validation_error_t error{};

    constexpr explicit operator bool() const noexcept { return error == authored_validation_error_t::none; }
    constexpr auto operator==(authored_validation_result_t const&) const noexcept -> bool = default;
};

// validates the device and what the profile holds besides its curves
//
// Parameters already apply their own constraints, so this checks only what those constraints allow.
//
// The curve builder admits the curves when the gain is compiled. A consumer without a valid device needs that check
// too, so it does not belong here.
template <typename t_half_life_builder_t> struct authored_validator_t
{
    using half_life_builder_t = t_half_life_builder_t;
    using result_t = authored_validation_result_t;

    [[no_unique_address]] half_life_builder_t build_half_life;

    auto operator()(model::device_t const& device, model::profile_t const& profile) const -> result_t
    {
        if (device.dpi.value() == 0) return {.error = authored_validation_error_t::dpi};
        if (profile.output_dpi.value() == 0
            || static_cast<uint128_t>(profile.output_dpi.value())
                > static_cast<uint128_t>(device.dpi.value()) * pipeline_t::max_output_scale)
        {
            return {.error = authored_validation_error_t::output_dpi};
        }
        if (profile.filter_halflife.value() > 0
            && build_half_life(profile.filter_halflife.value()) == pipeline_t::duration_t{})
        {
            return {.error = authored_validation_error_t::filter_half_life_underflow};
        }

        return {};
    }
};

} // namespace crv::pipeline::configuration::construction
