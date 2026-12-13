// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/float_extraction.hpp>
#include <crv/math/integer.hpp>
#include <crv/math/limits.hpp>
#include <climits>
#include <optional>

namespace crv::spline {

/// quantizes an extracted coefficient at a requested exponent without saturation
///
/// The result represents q * 2^exponent. The injected shifter must implement nearest-even right shifts without
/// bias overflow and exact left shifts. A successful zero is distinct from an unrepresentable coefficient.
template <signed_integral value_t, typename shifter_t> struct coefficient_quantizer_t
{
    [[no_unique_address]] shifter_t shifter;

    /// returns the rounded significand if it fits the inclusive field limits
    template <signed_integral src_t>
    constexpr auto operator()(scaled_int_t<src_t> source, int_t exponent, value_t lower, value_t upper) const noexcept
        -> std::optional<value_t>
    {
        if (lower > upper) return std::nullopt;
        if (source.significand == 0) return checked(value_t{0}, lower, upper);
        if (source.exponent == exponent) return checked(source.significand, lower, upper);

        // Unsigned subtraction computes the nonnegative distance even between extreme signed exponents.
        if (source.exponent < exponent)
        {
            auto const shift = static_cast<uint_t>(exponent) - static_cast<uint_t>(source.exponent);
            // At the full source width even the signed minimum is only a half unit, which rounds to zero.
            if (shift >= sizeof(src_t) * CHAR_BIT) return checked(value_t{0}, lower, upper);
            return checked(shifter.shr(source.significand, int_cast<int_t>(shift)), lower, upper);
        }

        auto const shift = static_cast<uint_t>(source.exponent) - static_cast<uint_t>(exponent);
        if (shift >= sizeof(value_t) * CHAR_BIT) return std::nullopt;
        // Prove the exact left shift fits the container before converting or shifting the source.
        auto const min_source = min<value_t>() >> shift;
        auto const max_source = max<value_t>() >> shift;
        if (source.significand < min_source || source.significand > max_source) return std::nullopt;
        return checked(shifter.shl(int_cast<value_t>(source.significand), int_cast<int_t>(shift)), lower, upper);
    }

private:
    template <signed_integral src_t>
    constexpr auto checked(src_t value, value_t lower, value_t upper) const noexcept -> std::optional<value_t>
    {
        if (value < lower || value > upper) return std::nullopt;
        return int_cast<value_t>(value);
    }
};

} // namespace crv::spline
