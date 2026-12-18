// SPDX-License-Identifier: MIT

/// \file
/// \brief convergence test
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <algorithm>
#include <cassert>
#include <concepts>
#include <limits>

namespace crv::spline {

/// decides if an interval should subdivide
///
/// min_width applies only to new AMR children. Existing knots may already define a narrower interval.
///
/// The global tolerance is admitted once, at construction, so an invalid tolerance fails before any target is sampled.
/// Each call then compares an admitted residual against an effective tolerance that is valid by construction: the
/// residual's scale is finite and nonnegative at publication, relative_noise_margin is a positive fraction below one,
/// so their product is finite and nonnegative, and the larger of that and an admitted tolerance is too. The call needs
/// no checks of its own.
template <std::floating_point scalar_t, is_fixed t_x_t, int_t log2_min_width> class subdivision_predicate_t
{
public:
    using x_t = t_x_t;

    static_assert(x_t::frac_bits + log2_min_width >= 0, "x_t precision cannot represent min_width");

    static constexpr auto min_width = log2_min_width >= 0 ? (x_t{1} << log2_min_width) : (x_t{1} >> -log2_min_width);

    // rounding-noise allowance in ulps
    //
    // Covers floating construction, fixed-segment evaluation, and residual measurement together.
    static constexpr auto ops_per_sample = int_t{16};
    static constexpr auto ulps_per_op = int_t{4};
    static constexpr auto relative_noise_margin
        = std::numeric_limits<scalar_t>::epsilon() * scalar_t{ops_per_sample * ulps_per_op};

    // a finite nonnegative scale times this margin cannot overflow or change sign
    static_assert(scalar_t{0} < relative_noise_margin && relative_noise_margin < scalar_t{1});

    /// compares against global_tolerance, or the rounding-noise allowance where that is larger
    ///
    /// Zero is valid and leaves only the rounding-noise allowance.
    ///
    /// \throws spline_tolerance_exception_t<scalar_t> unless global_tolerance is finite and nonnegative
    constexpr explicit subdivision_predicate_t(scalar_t global_tolerance)
        : global_tolerance_{admit_spline_tolerance(global_tolerance)}
    {}

    constexpr auto global_tolerance() const noexcept -> scalar_t { return global_tolerance_; }

    /// \pre interval has an approximation, published by interval_factory_t
    constexpr auto operator()(auto const& interval) const noexcept -> bool
    {
        assert(interval.approximation.has_value());
        auto const noise_floor = interval.approximation->residual.scale * relative_noise_margin;
        auto const local_tolerance = std::max(global_tolerance_, noise_floor);

        return can_subdivide(interval.subdomain) && interval.approximation->residual.metric_error > local_tolerance;
    }

private:
    scalar_t global_tolerance_;

    static constexpr auto can_subdivide(auto const& subdomain) noexcept -> bool
    {
        auto const midpoint = subdomain.midpoint_x;
        if (!(subdomain.left_x < midpoint && midpoint < subdomain.right_x)) return false;

        return midpoint - subdomain.left_x >= min_width && subdomain.right_x - midpoint >= min_width;
    }
};

} // namespace crv::spline
