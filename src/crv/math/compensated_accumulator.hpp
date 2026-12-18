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
/// Kahan summation tracks the error from each addition, then reintroduces it in the next, increasing the accuracy of
/// the sum overall.
///
/// This is a minimal implementation meant to be a drop-in replacement for simple sums consisting soley as a series of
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

    constexpr operator scalar_t() const { return sum + compensation; }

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
