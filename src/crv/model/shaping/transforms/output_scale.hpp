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

enum class output_scale_error_t : uint8_t
{
    scale_not_finite,
    scale_not_positive,
};

/// positive output scale
///
/// Evaluates S(y) = scale * y as plain floating-point arithmetic. Overflow gives an infinity, and nonfinite input stays
/// nonfinite, so a later check still sees either one.
template <std::floating_point t_scalar_t> class output_scale_t
{
public:
    using scalar_t = t_scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using construction_result_t = std::expected<output_scale_t, output_scale_error_t>;

    [[nodiscard]] static auto construct(scalar_t scale) -> construction_result_t
    {
        if (!std::isfinite(scale)) return std::unexpected{output_scale_error_t::scale_not_finite};
        if (scale <= scalar_t{0}) return std::unexpected{output_scale_error_t::scale_not_positive};
        return output_scale_t{scale};
    }

    [[nodiscard]] auto apply(scalar_t output) const noexcept -> scalar_t { return scale_ * output; }
    [[nodiscard]] auto apply(jet_t output) const noexcept -> jet_t { return scale_ * output; }

private:
    constexpr explicit output_scale_t(scalar_t scale) noexcept : scale_{scale} {}

    scalar_t scale_;
};

} // namespace crv::shaping::transforms
