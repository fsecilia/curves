// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/int_traits.hpp>
#include <crv/math/integer.hpp>
#include <crv/math/limits.hpp>
#include <climits>

namespace crv::spline {

/// represents a closed integer interval
template <signed_integral value_t> struct integer_interval_t
{
    value_t lower;
    value_t upper;

    constexpr auto operator==(integer_interval_t const&) const noexcept -> bool = default;
};

/// encloses the integer accumulator of a fixed-point Horner chain
///
/// Both endpoints use the same radix. The caller tracks that radix separately. Each step encloses the result over
/// every raw coordinate in [0, width], including the right endpoint. Repeated coordinates are correlated, so the
/// enclosure need not be tight. The injected shifter must round monotonically, with a nonnegative bias of at most
/// half a shift unit.
template <signed_integral value_t, typename shifter_t> struct horner_bounds_propagator_t
{
    using wide_t = widened_t<value_t>;
    using bounds_t = integer_interval_t<value_t>;
    using aligned_bounds_t = integer_interval_t<wide_t>;

    static constexpr auto wide_bits = int_t{sizeof(wide_t) * CHAR_BIT};

    [[no_unique_address]] shifter_t shifter;

    /// propagates one rounded multiply-add, leaving the bounds unchanged on failure
    [[nodiscard]] constexpr auto try_apply(
        bounds_t& bounds, value_t coefficient, int_t shift, value_t width) const noexcept -> bool
    {
        if (bounds.lower > bounds.upper || width < 0 || shift < 0 || shift >= wide_bits) return false;

        // Two narrow signed operands fit in a double-width product with room for the largest rounding bias.
        auto const product_lower = bounds.lower < 0 ? static_cast<wide_t>(widen(bounds.lower) * width) : wide_t{0};
        auto const product_upper = bounds.upper > 0 ? static_cast<wide_t>(widen(bounds.upper) * width) : wide_t{0};
        auto const aligned_lower = shifter.shr(product_lower, shift);
        auto const aligned_upper = shifter.shr(product_upper, shift);
        if (aligned_lower < widen(min<value_t>()) || aligned_upper > widen(max<value_t>())) return false;

        // Runtime narrows the rounded product before adding the coefficient. Both operations must fit separately.
        auto const next_lower = aligned_lower + widen(coefficient);
        auto const next_upper = aligned_upper + widen(coefficient);
        if (next_lower < widen(min<value_t>()) || next_upper > widen(max<value_t>())) return false;

        bounds.lower = int_cast<value_t>(next_lower);
        bounds.upper = int_cast<value_t>(next_upper);
        return true;
    }

    /// encloses the final widened shift before output saturation, leaving result unchanged on failure
    [[nodiscard]] constexpr auto try_align(bounds_t bounds, int_t shift, aligned_bounds_t& result) const noexcept
        -> bool
    {
        if (bounds.lower > bounds.upper || shift <= -wide_bits || shift >= wide_bits) return false;

        if (shift >= 0)
        {
            // The narrow endpoints leave enough headroom for every valid right-shift rounding bias.
            result = {
                .lower = shifter.shr(widen(bounds.lower), shift),
                .upper = shifter.shr(widen(bounds.upper), shift),
            };
            return true;
        }

        auto const left_shift = -shift;
        if (widen(bounds.lower) < (min<wide_t>() >> left_shift)) return false;
        if (widen(bounds.upper) > (max<wide_t>() >> left_shift)) return false;

        result = {
            .lower = shifter.shl(widen(bounds.lower), left_shift),
            .upper = shifter.shl(widen(bounds.upper), left_shift),
        };
        return true;
    }
};

} // namespace crv::spline
