// SPDX-License-Identifier: MIT

/// \file
/// \brief refinement policy for monotone integrands
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/construction/subdivider.hpp>

namespace crv::quadrature::construction {

/// augments rule-based convergence with the monotone residual audit
template <typename t_refinement_predicate_t, typename t_residual_audit_t> struct monotone_refinement_policy_t
{
    using refinement_predicate_t = t_refinement_predicate_t;
    using residual_audit_t = t_residual_audit_t;
    using scalar_t = refinement_predicate_t::scalar_t;

    [[no_unique_address]] refinement_predicate_t should_refine;
    [[no_unique_address]] residual_audit_t audit_residual;

    /// \pre mean_tolerance is finite and positive, and the integrand is monotone on the parent interval
    /// between its one-sided endpoints
    constexpr auto operator()(auto const& integral, auto const& segment, auto const& refinement, int_t depth_limit,
        scalar_t mean_tolerance) const -> refinement_decision_t
    {
        auto decision = should_refine(segment, refinement.refined_integral, refinement.refined_error, depth_limit,
            refinement.children_resolved, false);

        // Only audit an interval that the rule comparison would otherwise accept. Reuse the same structural limits
        // on an audit request, without changing the measured quadrature error.
        if (!decision.refine && !decision.refinement_limited
            && audit_residual(integral, segment, refinement, mean_tolerance))
        {
            decision = should_refine(segment, refinement.refined_integral, refinement.refined_error, depth_limit,
                refinement.children_resolved, true);
        }
        return decision;
    }
};

} // namespace crv::quadrature::construction
