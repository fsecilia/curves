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
/// Both endpoints use the same radix. The caller tracks that radix separately. Each operation encloses its result over
/// every raw coordinate in a closed, nonnegative coordinate interval, including both endpoints. Repeated coordinates
/// are correlated, so the enclosure need not be tight.
///
/// For a nonnegative coordinate, the product of an accumulator and a coordinate is monotone in the accumulator, so the
/// corner products of the two intervals enclose every runtime product. The injected shifter must round monotonically,
/// with a nonnegative bias of at most half a shift unit, so shifting those corners encloses every shifted product.
///
/// Every coordinate is a nonnegative narrow value, below 2^(n - 1) for an n-bit narrow type. An accumulator's
/// magnitude is at most 2^(n - 1). Their product's magnitude is therefore below 2^(2n - 2), and adding any valid
/// right-shift bias, at most 2^(2n - 2), cannot overflow the 2n-bit wide type.
template <signed_integral value_t, typename shifter_t> struct horner_bounds_propagator_t
{
    using wide_t = widened_t<value_t>;
    using bounds_t = integer_interval_t<value_t>;
    using aligned_bounds_t = integer_interval_t<wide_t>;

    static constexpr auto wide_bits = int_t{sizeof(wide_t) * CHAR_BIT};
    static_assert(sizeof(wide_t) == 2 * sizeof(value_t));

    [[no_unique_address]] shifter_t shifter;

    /// propagates one rounded multiply-add over a closed coordinate interval, leaving bounds unchanged on failure
    [[nodiscard]] constexpr auto try_apply(
        bounds_t& bounds, value_t coefficient, int_t shift, bounds_t coordinates) const noexcept -> bool
    {
        if (!is_valid(bounds) || !is_valid_coordinates(coordinates) || shift < 0 || shift >= wide_bits) return false;

        auto const products = enclose_products(bounds, coordinates);
        auto const aligned_lower = shifter.shr(products.lower, shift);
        auto const aligned_upper = shifter.shr(products.upper, shift);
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
        if (!is_valid(bounds) || shift <= -wide_bits || shift >= wide_bits) return false;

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

    /// encloses the widened shift of the accumulator times every coordinate in a closed interval
    ///
    /// The product is formed in the wide type before the shift, so it never passes through a narrow or output-sized
    /// intermediate. A degenerate accumulator and coordinate interval therefore gives the shifted runtime product
    /// exactly. Leaves result unchanged on failure.
    [[nodiscard]] constexpr auto try_weight(
        bounds_t bounds, int_t shift, bounds_t coordinates, aligned_bounds_t& result) const noexcept -> bool
    {
        if (!is_valid(bounds) || !is_valid_coordinates(coordinates) || shift <= -wide_bits || shift >= wide_bits)
        {
            return false;
        }

        auto const products = enclose_products(bounds, coordinates);
        if (shift >= 0)
        {
            result = {
                .lower = shifter.shr(products.lower, shift),
                .upper = shifter.shr(products.upper, shift),
            };
            return true;
        }

        auto const left_shift = -shift;
        if (products.lower < (min<wide_t>() >> left_shift)) return false;
        if (products.upper > (max<wide_t>() >> left_shift)) return false;

        result = {
            .lower = shifter.shl(products.lower, left_shift),
            .upper = shifter.shl(products.upper, left_shift),
        };
        return true;
    }

private:
    constexpr auto is_valid(bounds_t bounds) const noexcept -> bool { return bounds.lower <= bounds.upper; }

    constexpr auto is_valid_coordinates(bounds_t coordinates) const noexcept -> bool
    {
        return 0 <= coordinates.lower && coordinates.lower <= coordinates.upper;
    }

    /// encloses accumulator times coordinate from the corner products, which fit the wide type exactly
    constexpr auto enclose_products(bounds_t bounds, bounds_t coordinates) const noexcept -> aligned_bounds_t
    {
        auto const lower_coordinate = bounds.lower < 0 ? coordinates.upper : coordinates.lower;
        auto const upper_coordinate = bounds.upper < 0 ? coordinates.lower : coordinates.upper;
        return {
            .lower = int_cast<wide_t>(widen(bounds.lower) * widen(lower_coordinate)),
            .upper = int_cast<wide_t>(widen(bounds.upper) * widen(upper_coordinate)),
        };
    }
};

} // namespace crv::spline
