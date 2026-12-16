// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <cmath>
#include <concepts>
#include <expected>

namespace crv::shaping::transforms {

enum class output_position_error_t : uint8_t
{
    source_level_not_finite,
    target_level_not_finite,
};

/// maps one output level onto another by vertical translation
///
/// Evaluates P(y) = (y - source_level) + target_level. Source and target levels are kept separate to preserve a fixed
/// target exactly when y == source_level, even when their magnitudes differ substantially.
///
/// This is plain floating-point arithmetic. Overflow in either step gives an infinity, and nonfinite input stays
/// nonfinite, so a later check still sees either one.
template <std::floating_point t_scalar_t> class output_position_t
{
public:
    using scalar_t = t_scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using construction_result_t = std::expected<output_position_t, output_position_error_t>;

    [[nodiscard]] static auto construct(scalar_t source_level, scalar_t target_level) -> construction_result_t
    {
        if (!std::isfinite(source_level)) { return std::unexpected{output_position_error_t::source_level_not_finite}; }
        if (!std::isfinite(target_level)) { return std::unexpected{output_position_error_t::target_level_not_finite}; }
        return output_position_t{source_level, target_level};
    }

    [[nodiscard]] auto apply(scalar_t output) const noexcept -> scalar_t
    {
        return (output - source_level_) + target_level_;
    }

    [[nodiscard]] auto apply(jet_t output) const noexcept -> jet_t { return (output - source_level_) + target_level_; }

private:
    constexpr output_position_t(scalar_t source_level, scalar_t target_level) noexcept
        : source_level_{source_level}, target_level_{target_level}
    {}

    scalar_t source_level_;
    scalar_t target_level_;
};

} // namespace crv::shaping::transforms
