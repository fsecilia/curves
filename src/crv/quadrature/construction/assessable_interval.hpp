// SPDX-License-Identifier: MIT

/// \file
/// \brief admission of intervals that adaptive refinement can assess
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/integral.hpp>
#include <concepts>
#include <numeric>

namespace crv::quadrature::construction {

/// requires an interval whose rule estimate can serve as a refinement baseline
///
/// Refinement judges an interval by comparing its coarse estimate with the sum of its children's estimates. That
/// comparison needs a midpoint strictly between the bounds. Between adjacent scalars the midpoint rounds to one of
/// them, so one child would repeat the parent and the difference would be zero whatever the true error.
///
/// The comparison also needs the interval's own samples to be resolved, as the integral classifies them. When samples
/// coincide or touch a bound, the coarse estimate is not an independent baseline. A step at a bound can then be
/// sampled on its wrong side by parent and children alike, and their agreement looks like convergence.
///
/// Resolved samples include the midpoint, so the first check matters only for precedence: adjacent scalars keep
/// reporting no_interior_midpoint. Neither check evaluates the integrand. Passing both establishes only that the
/// ordinary Gauss-Kronrod comparison applies, not that the estimate is accurate. A caller that splits the interval
/// computes std::midpoint(left, right) itself; that is the value checked here.
///
/// \throws adaptive_exception_t<scalar_t> over [left, right], with no_interior_midpoint or unresolved_parent_geometry
template <std::floating_point scalar_t>
constexpr auto require_assessable(classifies_geometry<scalar_t> auto const& integral, scalar_t left, scalar_t right)
    -> void
{
    using enum adaptive_error_reason_t;

    auto const reject = [=] [[noreturn]] (adaptive_error_reason_t reason) {
        throw adaptive_exception_t<scalar_t>{
            adaptive_error_t<scalar_t>{.reason = reason, .left = left, .right = right}};
    };

    auto const midpoint = std::midpoint(left, right);
    if (midpoint == left || midpoint == right) reject(no_interior_midpoint);
    if (!integral.resolves(left, right)) reject(unresolved_parent_geometry);
}

} // namespace crv::quadrature::construction
