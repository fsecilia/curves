// SPDX-License-Identifier: MIT

/// \file
/// \brief geometric eligibility for subdivision
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <cassert>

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
///
/// The minimum width depends on the split, which is the knot that both children share:
///
///     min(min_width, split*2^log2_min_width_ratio)
///
/// A curve can keep changing all the way down to the origin, as a small power of x does. A constant minimum would stop
/// refining it at one width, however much it still changes inside. Below the crossover, where both terms are equal, the
/// minimum is proportional to the split instead, so every octave can be refined to the same relative width. From the
/// crossover up, the minimum is exactly min_width.
///
/// The proportional term rounds down to the fixed grid. Once it rounds to zero, a distinct midpoint is enough. The
/// ratio is less than one, so a subdomain that starts at the origin can always be bisected until it is one quantum
/// wide.
template <is_fixed t_x_t, int_t log2_min_width, int_t log2_min_width_ratio> struct subdivision_geometry_classifier_t
{
    using x_t = t_x_t;

    static_assert(x_t::frac_bits + log2_min_width >= 0, "x_t precision cannot represent min_width");
    static_assert(log2_min_width_ratio < 0, "min_width_at would restrict subdomains that start at the origin");

    /// largest minimum width, which applies from the crossover up
    static constexpr auto min_width = log2_min_width >= 0 ? (x_t{1} << log2_min_width) : (x_t{1} >> -log2_min_width);

    /// minimum width of both children of a split
    ///
    /// \pre split is nonnegative
    constexpr auto min_width_at(x_t split) const noexcept -> x_t
    {
        assert(split >= x_t{0});
        return min(min_width, split >> -log2_min_width_ratio);
    }

    /// \pre the subdomain lies in [0, +inf)
    constexpr auto operator()(auto const& subdomain) const noexcept -> subdivision_geometry_t
    {
        using enum subdivision_geometry_t;

        auto const midpoint = subdomain.midpoint_x;
        if (!(subdomain.left_x < midpoint && midpoint < subdomain.right_x)) return no_interior_midpoint;

        auto const left_width = midpoint - subdomain.left_x;
        auto const right_width = subdomain.right_x - midpoint;
        auto const required_width = min_width_at(midpoint);
        if (left_width < required_width || right_width < required_width) return children_below_min_width;

        return children_meet_min_width;
    }
};

} // namespace crv::spline
