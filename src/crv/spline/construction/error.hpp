// SPDX-License-Identifier: MIT

/// \file
/// \brief spline construction errors
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>

namespace crv::spline {

enum class spline_construction_error_reason_t
{
    // Seed knots are not strictly increasing inside the open domain. left is the previous knot, or the origin, and
    // right is the rejected knot, so left >= right is expected here.
    invalid_seed_partition,

    // left and right span the whole domain when the seed partition alone needs too many segments
    segment_budget_exhausted,
    minimum_interval_width,
    gain_anchor_not_representable,

    // The exponent search found no admissible encoding under its policy. The search stops at the first unproved output
    // range rather than trying every allocation, so this does not prove that no encoding exists. The interval factory
    // turns it into mandatory refinement, so spline generation reports the refinement failure instead.
    segment_not_representable,
    locator_not_representable,
    tangent_not_representable,

    // The target's gain falls at the domain end by more than rounding. The extension past it is never decreasing, and
    // splitting the interval would not change the target, so construction stops without refining further.
    final_gain_decreasing,
};

/// identifies the interval that could not be built
template <is_fixed t_x_t> struct spline_construction_error_t
{
    using x_t = t_x_t;

    spline_construction_error_reason_t reason;
    x_t left;
    x_t right;

    constexpr auto operator==(spline_construction_error_t const&) const noexcept -> bool = default;
};

} // namespace crv::spline
