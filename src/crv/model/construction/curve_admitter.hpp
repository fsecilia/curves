// SPDX-License-Identifier: MIT

/// \file
/// \brief admits the active authored curve config before anything is constructed from it
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/model/config.hpp>
#include <crv/transitions/continuity.hpp>
#include <crv/tuple.hpp>
#include <cstddef>
#include <expected>

namespace crv::model::construction {

/// reason that the active curve config cannot be constructed, whatever its specific curve is
enum class curve_admission_error_t : uint8_t
{
    curve_id,
    curve_interpretation,
    offset_continuity,
    unsupported_shaping,
    positioning_mode,
    fixed_anchor_negative,
};

/// validates the active curve selection and what every curve config shares
///
/// Parameters already apply their own constraints, so this checks only what those constraints allow. That includes
/// shaping that can be authored but is not constructed yet. Rejecting it here keeps it from being silently ignored.
///
/// It does not check whether the active curve exists for its specific config. Only the curve knows that, so
/// authored_curve_factory_t reports it.
struct curve_admitter_t
{
    using error_t = curve_admission_error_t;
    using result_t = std::expected<void, error_t>;

    [[nodiscard]] auto operator()(curves_t const& curves) const -> result_t
    {
        auto const curve_index = static_cast<int_t>(curves.active.value());
        if (curve_index < 0 || curve_index >= curves_count) return std::unexpected{error_t::curve_id};

        auto result = result_t{};
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curve_index),
            [&](auto const& curve_config) { result = admit_curve_config(curve_config); });
        return result;
    }

private:
    template <typename curve_config_t> static auto admit_curve_config(curve_config_t const& curve_config) -> result_t
    {
        auto const interpretation = curve_config.interpretation.value();
        if (interpretation != curves::curve_interpretation_t::gain
            && interpretation != curves::curve_interpretation_t::sensitivity)
        {
            return std::unexpected{error_t::curve_interpretation};
        }

        return admit_common(curve_config.common);
    }

    static auto admit_common(common_curve_config_t const& config) -> result_t
    {
        if (!is_valid(config.offset.continuity.value())) return std::unexpected{error_t::offset_continuity};

        auto const defaults = common_curve_config_t{};
        if (!is_neutral(config.offset) || config.ceiling != defaults.ceiling)
        {
            return std::unexpected{error_t::unsupported_shaping};
        }

        auto const mode = config.anchor.mode.value();
        if (mode != anchor_mode_t::offset && mode != anchor_mode_t::fixed)
        {
            return std::unexpected{error_t::positioning_mode};
        }

        if (mode == anchor_mode_t::fixed && config.anchor.height.value() < 0)
        {
            return std::unexpected{error_t::fixed_anchor_negative};
        }
        return {};
    }

    static constexpr auto is_valid(transitions::continuity_t continuity) noexcept -> bool
    {
        using enum transitions::continuity_t;
        switch (continuity)
        {
            case c1:
            case c2:
            case c3:
            case cinfinity: return true;
        }
        return false;
    }

    // tests only geometry, because continuity has no effect without it
    static constexpr auto is_neutral(offset_t const& offset) noexcept -> bool
    {
        return offset.begin.value() == 0 && offset.width.value() == 0;
    }
};

} // namespace crv::model::construction
