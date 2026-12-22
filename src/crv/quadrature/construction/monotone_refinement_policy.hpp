// SPDX-License-Identifier: MIT

/// \file
/// \brief refinement policy for monotone integrands
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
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

    /// \pre mean_tolerance is finite and positive, and the integrand is monotone on the parent interval
    /// between its one-sided endpoints
    constexpr auto operator()(auto const& integral, auto const& segment, auto const& refinement, int_t depth_limit,
        scalar_t mean_tolerance) const -> refinement_decision_t
    {
        auto const noise_floor = allow_noise.area(segment, refinement);
        auto decision = should_refine.decide(
            segment, noise_floor, refinement.refined_error, depth_limit, refinement.children_resolved, false);

        // Only audit an interval that the rule comparison would otherwise accept. Reuse the same structural limits
        // on an audit request, without changing the measured quadrature error.
        if (!decision.refine && !decision.refinement_limited
            && audit_residual(integral, segment, refinement, mean_tolerance))
        {
            decision = should_refine.decide(
                segment, noise_floor, refinement.refined_error, depth_limit, refinement.children_resolved, true);
        }
        return decision;
    }
};

} // namespace crv::quadrature::construction
