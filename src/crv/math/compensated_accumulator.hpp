// SPDX-License-Identifier: MIT

/// \file
/// \brief provides an accumulator using Kahan summation to compensate for precision loss during addition
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <cmath>

namespace crv {

/// accumulates using Kahan summation
///
/// Kahan summation carries the rounding error of each addition into the next one. This keeps the error from growing
/// with the number of additions the way it does in a plain running sum. This is the conventional form of the
/// algorithm. After each addition, compensation holds the negated low-order part that was lost when the sum was
/// rounded, and the next addition subtracts it from the incoming value. The accumulated result is sum alone. Adding
/// compensation to it would apply the correction with the wrong sign and double the error of the last rounding. The
/// Neumaier variant does add its correction at the end, but it accumulates that term with the opposite sign.
///
/// The result is not always correctly rounded. Its error is bounded relative to the sum of the magnitudes of the terms,
/// not relative to the total, so cancellation between large terms can lose small ones entirely: adding 1, 2^100, 1,
/// and -2^100 gives 0.
///
/// The conversion reports the sum even when the state is no longer usable. The compensation can overflow while the sum
/// is still finite, and the next addition would then be lost. Check isfinite() when the validity of the state matters,
/// not just the converted value.
///
/// This is a minimal implementation meant to be a drop-in replacement for simple sums consisting solely of a series of
/// operator +=, then reading the final value.
template <typename scalar_t> struct compensated_accumulator_t
{
    scalar_t sum = scalar_t{0};
    scalar_t compensation = scalar_t{0};

    constexpr auto operator+=(scalar_t value) -> void
    {
        auto const y = value - compensation;
        auto const t = sum + y;
        compensation = (t - sum) - y;
        sum = t;
    }

    /// returns the accumulated sum; the compensation only corrects later additions
    constexpr operator scalar_t() const { return sum; }

    /// tests whether both the sum and the compensation are finite
    ///
    /// A finite sum does not imply a finite compensation. Adding a value near the largest finite scalar to a total of
    /// the opposite sign can round the sum to a finite value while the compensation overflows. The next addition would
    /// then be lost, so that state is not usable even though the sum looks fine.
    friend constexpr auto isfinite(compensated_accumulator_t const& accumulator) noexcept -> bool
    {
        using std::isfinite;
        return isfinite(accumulator.sum) && isfinite(accumulator.compensation);
    }

    constexpr auto operator<=>(compensated_accumulator_t const&) const noexcept -> auto = default;
    constexpr auto operator==(compensated_accumulator_t const&) const noexcept -> bool = default;
};

} // namespace crv
