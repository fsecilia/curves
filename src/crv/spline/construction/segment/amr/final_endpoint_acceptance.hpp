// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/spline/construction/segment/amr/approximation_assessor.hpp>
#include <cmath>
#include <concepts>
#include <optional>

namespace crv::spline {

/// what the target says about gain at the final endpoint R
///
/// Transfer is T(x) = x G(x), so T'(R) - G(R) = R G'(R). Comparing the two fields therefore gives the direction of gain
/// without a gain derivative, whichever way the curve was authored.
template <std::floating_point t_scalar_t> struct final_endpoint_target_t
{
    using scalar_t = t_scalar_t;

    scalar_t gain;
    scalar_t transfer_derivative;

    constexpr auto operator==(final_endpoint_target_t const&) const noexcept -> bool = default;
};

/// decides whether a final endpoint can seed tangent construction, and with what slope
///
/// The extension needs a nonnegative slope. A Hermite segment matches the target's transfer and derivative at R, so
/// before rounding its gain slope there is (T'(R) - G(R)) / R, however wide the segment is. When gain is flat, that
/// difference is only rounding, and it is as likely to be negative as positive. Subdivision can't remove it.
///
/// A negative encoded slope is therefore judged by the target, not by its own size. If the target's gain falls by no
/// more than the rounding-noise allowance, the endpoint is flat and the slope is zero. Scaling the allowance by the
/// interval's width instead would accept any falling target once the interval was narrow enough.
template <is_fixed y_t, std::floating_point scalar_t> struct final_endpoint_acceptance_t
{
    using target_t = final_endpoint_target_t<scalar_t>;

    /// largest fall in target gain that is still flat, relative to that gain
    static constexpr auto relative_noise_margin = approximation_assessor_t<scalar_t>::relative_noise_margin;

    /// returns the slope to extend from, or nothing if the endpoint is not usable
    ///
    /// \pre target is finite
    constexpr auto operator()(y_t encoded_anchor, scalar_t right_gain_slope, target_t target,
        y_t y_limit) const noexcept -> std::optional<scalar_t>
    {
        if (encoded_anchor < y_t{0} || encoded_anchor > y_limit) return std::nullopt;
        if (right_gain_slope >= scalar_t{0}) return right_gain_slope;
        if (!std::isfinite(right_gain_slope)) return std::nullopt;

        auto const fall = target.gain - target.transfer_derivative;
        if (fall <= abs(target.gain) * relative_noise_margin) return scalar_t{0};
        return std::nullopt;
    }
};

} // namespace crv::spline
