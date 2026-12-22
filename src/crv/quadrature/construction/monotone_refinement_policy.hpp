// SPDX-License-Identifier: MIT

/// \file
/// \brief refinement policy for monotone integrands
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/subdivider.hpp>

namespace crv::quadrature::construction {

/// augments rule-based convergence with the monotone residual audit
///
/// The rule comparison allows for integrand noise on a steep interval, not just noise relative to its area. The same
/// allowance is expected of the residual audit, since either one can otherwise subdivide indefinitely on noise alone.
template <typename t_refinement_predicate_t, typename t_noise_allowance_t, typename t_residual_audit_t>
struct monotone_refinement_policy_t
{
    using refinement_predicate_t = t_refinement_predicate_t;
    using noise_allowance_t = t_noise_allowance_t;
    using residual_audit_t = t_residual_audit_t;
    using scalar_t = refinement_predicate_t::scalar_t;

    [[no_unique_address]] refinement_predicate_t should_refine;
    [[no_unique_address]] noise_allowance_t allow_noise;
    [[no_unique_address]] residual_audit_t audit_residual;

    /// The origin allowance adjusts the tolerance share and the structural limits near 0, for the rule comparison and
    /// the audit alike. A requested depth limit above its own is kept.
    ///
    /// \pre mean_tolerance is finite and positive, and the integrand is monotone on the parent interval
    /// between its one-sided endpoints
    constexpr auto operator()(auto const& integral, auto const& segment, auto const& refinement, int_t depth_limit,
        scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> refinement_decision_t
    {
        auto const tolerance = segment.tolerance * origin_allowance.tolerance_scale(segment.left, segment.right);
        auto const allowance = max(tolerance, allow_noise.area(segment, refinement));
        auto const limits = origin_allowance.extends_limits(segment.left)
            ? refinement_limits_t<scalar_t>{.depth = max(depth_limit, origin_allowance.depth_limit), .min_width = 0}
            : refinement_limits_t<scalar_t>{.depth = depth_limit, .min_width = refinement_predicate_t::min_width};
        auto decision = should_refine.decide(
            segment, allowance, refinement.refined_error, limits, refinement.children_resolved, false);

        // Only audit an interval that the rule comparison would otherwise accept. Reuse the same structural limits
        // on an audit request, without changing the measured quadrature error.
        if (!decision.refine && !decision.refinement_limited
            && audit_residual(integral, segment, refinement, mean_tolerance, origin_allowance))
        {
            decision = should_refine.decide(
                segment, allowance, refinement.refined_error, limits, refinement.children_resolved, true);
        }
        return decision;
    }
};

} // namespace crv::quadrature::construction
