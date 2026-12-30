// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/construction/gap_audit.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/parent_audit.hpp>
#include <concepts>
#include <utility>

namespace crv::quadrature::construction {

// requests refinement when the parent-model consistency or gap audit fails
template <std::floating_point t_scalar_t, typename t_parent_audit_t, typename t_gap_audit_t> struct residual_audit_t
{
    using scalar_t = t_scalar_t;
    using parent_audit_t = t_parent_audit_t;
    using gap_audit_t = t_gap_audit_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;

    [[no_unique_address]] parent_audit_t audit_parent;
    [[no_unique_address]] gap_audit_t audit_gaps;

    /// returns true if the audit requests further subdivision
    ///
    /// A gap audit uses only a successfully challenged parent model. Neither stage replaces or inflates the
    /// quadrature error estimate. Missing or invalid observations prevent construction rather than requesting
    /// subdivision, since no valid audit has been performed.
    ///
    /// \pre the integrand is monotone between the one-sided bounds of the parent interval
    /// \pre mean_tolerance is finite and positive
    /// \throws adaptive_exception_t<scalar_t> if primary samples are missing or an observation is invalid
    constexpr auto operator()(auto const& integral, segment_t const& parent, refinement_t const& refinement,
        scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> bool
    {
        auto const reject = [&] [[noreturn]] (adaptive_error_reason_t reason) {
            throw adaptive_exception_t<scalar_t>{
                adaptive_error_t<scalar_t>{.reason = reason, .left = parent.left, .right = parent.right}};
        };

        auto model = audit_parent(integral, parent, refinement, mean_tolerance, origin_allowance);
        if (!model)
        {
            using enum parent_audit_error_t;
            switch (model.error())
            {
                case missing_primary_samples: reject(adaptive_error_reason_t::audit_samples_missing); break;
                case invalid_sample: reject(adaptive_error_reason_t::audit_sample_invalid); break;
                case insufficient_model_geometry:
                case model_construction_failed:
                case model_evaluation_failed:
                case residual_exceeds_tolerance: return true;
            }
            std::unreachable();
        }

        auto const result
            = audit_gaps(integral, parent, refinement, std::move(*model), mean_tolerance, origin_allowance);
        if (result) return false;

        using enum gap_audit_error_t;
        switch (result.error())
        {
            case invalid_sample: reject(adaptive_error_reason_t::audit_sample_invalid); break;
            case no_interior_midpoint:
            case uncertainty_not_representable:
            case model_evaluation_failed:
            case residual_exceeds_tolerance: return true;
        }
        std::unreachable();
    }
};

} // namespace crv::quadrature::construction
