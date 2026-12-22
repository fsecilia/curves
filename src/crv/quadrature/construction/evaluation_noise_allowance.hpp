// SPDX-License-Identifier: MIT

/// \file
/// \brief estimated effect of integrand rounding on convergence tests
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>

namespace crv::quadrature::construction {

/// estimates how much of a measured disagreement integrand rounding alone could explain
///
/// A computed integrand is typically only as accurate as its rounded argument and intermediates. Relative rounding of
/// size epsilon then moves f(x) by about epsilon * (|f(x)| + x * |f'(x)|). On a steep integrand, the slope term
/// dominates, so a multiple of |f(x)| alone can be too small by orders of magnitude. A disagreement below this scale
/// cannot be resolved by subdivision, which would keep comparing one rounding error with another.
///
/// Both operations estimate that scale from observations, replacing the slope with a secant between samples. They are
/// not bounds. In particular, they cannot see cancellation inside the integrand, which can round a small result at the
/// scale of a larger intermediate. Callers must accept no more than the requested tolerance or this allowance,
/// whichever is larger, and must report the measured disagreement unchanged.
template <std::floating_point t_scalar_t> struct evaluation_noise_allowance_t
{
    using scalar_t = t_scalar_t;
    using sample_t = construction::sample_t<scalar_t>;

    /// multiple of the noise scale that is attributed to rounding
    ///
    /// The noisiest sampled authored curve reached 9 epsilon. Interpolation through the parent nodes of the default
    /// rule can amplify that by at most 5.7, including the challenged sample's own noise, for a total just above 50.
    static constexpr auto relative_margin = std::numeric_limits<scalar_t>::epsilon() * scalar_t{64};

    /// estimates the noise in a model defect between two adjacent samples
    ///
    /// \pre samples are finite with 0 <= left.position < right.position
    constexpr auto defect(sample_t const& left, sample_t const& right) const noexcept -> scalar_t
    {
        auto const magnitude = relative_margin * std::max(abs(left.value), abs(right.value));
        auto const steepness = right.position / (right.position - left.position);
        return add_slope(magnitude, relative_margin * steepness, abs(right.value - left.value));
    }

    /// estimates the noise in a refined area
    ///
    /// Integrating the noise scale of a monotone integrand of constant sign over [a, b] gives at most the magnitude of
    /// its area plus b times its variation. The variation is measured over the samples of both children.
    ///
    /// \pre parent and refinement meet the segment and refinement contracts and cover the same interval in [0, +inf)
    constexpr auto area(auto const& parent, auto const& refinement) const noexcept -> scalar_t
    {
        auto lowest = std::numeric_limits<scalar_t>::infinity();
        auto highest = -lowest;
        for (auto const* child : {&refinement.left, &refinement.right})
        {
            for (auto const& sample : child->samples)
            {
                lowest = std::min(lowest, sample.value);
                highest = std::max(highest, sample.value);
            }
        }

        auto const magnitude = relative_margin * abs(refinement.refined_integral);
        if (highest < lowest) return magnitude; // no observations, so no slope estimate
        return add_slope(magnitude, relative_margin * parent.right, highest - lowest);
    }

private:
    // omits a slope term that cannot be represented, since an infinite allowance would accept anything
    static constexpr auto add_slope(scalar_t magnitude, scalar_t scale, scalar_t variation) noexcept -> scalar_t
    {
        auto const result = magnitude + scale * variation;
        return std::isfinite(result) ? result : magnitude;
    }
};

} // namespace crv::quadrature::construction
