// SPDX-License-Identifier: MIT

/// \file
/// \brief geometric eligibility for subdivision
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>

namespace crv::spline {

/// what a subdomain's geometry permits if it is bisected at its midpoint
///
/// Each value after the first implies a distinct interior midpoint. Children can't meet a minimum width without one.
enum class subdivision_geometry_t
{
    // the fixed-point midpoint coincides with an endpoint, so one child would be empty
    no_interior_midpoint,

    // bisection is possible, but at least one child would be narrower than the minimum width
    children_below_min_width,

    children_meet_min_width,
};

/// classifies whether a subdomain can be bisected, and whether its children would meet a minimum width
///
/// This reports geometry alone. It does not consider approximation quality, and the caller decides which refinement
/// the minimum width restricts. The width applies only to the children. Existing knots may already define a narrower
/// subdomain.
template <is_fixed t_x_t, int_t log2_min_width> struct subdivision_geometry_classifier_t
{
    using x_t = t_x_t;

    static_assert(x_t::frac_bits + log2_min_width >= 0, "x_t precision cannot represent min_width");

    static constexpr auto min_width = log2_min_width >= 0 ? (x_t{1} << log2_min_width) : (x_t{1} >> -log2_min_width);

    constexpr auto operator()(auto const& subdomain) const noexcept -> subdivision_geometry_t
    {
        using enum subdivision_geometry_t;

        auto const midpoint = subdomain.midpoint_x;
        if (!(subdomain.left_x < midpoint && midpoint < subdomain.right_x)) return no_interior_midpoint;

        auto const left_width = midpoint - subdomain.left_x;
        auto const right_width = subdomain.right_x - midpoint;
        if (left_width < min_width || right_width < min_width) return children_below_min_width;

        return children_meet_min_width;
    }
};

} // namespace crv::spline
