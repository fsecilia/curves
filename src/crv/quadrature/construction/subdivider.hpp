// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive subdivision loop
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <concepts>
#include <limits>
#include <optional>
#include <utility>

namespace crv::quadrature::construction {

/// outcome of applying the adaptive refinement policy
struct refinement_decision_t
{
    bool refine;
    bool refinement_limited;

    constexpr explicit operator bool() const noexcept { return refine; }
    constexpr auto operator==(refinement_decision_t const&) const noexcept -> bool = default;
};

/// decides whether a segment should be refined further
///
/// This cannot fail when its inputs meet the contracts of segment_t and refinement_t. The noise margin is below one, so
/// scaling a finite area by it cannot overflow. It may round to zero, which leaves only the segment's tolerance. If
/// that is zero too, only a zero error converges.
///
/// A refined error within the local tolerance converges unless an independent audit has requested refinement,
/// including when the children's geometry is unresolved. If either the area comparison or the audit requests
/// subdivision, refinement is structurally limited at the depth limit, at the minimum width, or when
/// either child is unresolved. Unresolved children cannot serve as baselines for another level, so the refined area is
/// accepted with its error and the limit is reported.
template <typename t_scalar_t> struct refinement_predicate_t
{
    using scalar_t = t_scalar_t;
    using segment_t = construction::segment_t<scalar_t>;

    static constexpr auto epsilon = std::numeric_limits<scalar_t>::epsilon();
    static constexpr auto min_width = epsilon * scalar_t{1024};
    static constexpr auto relative_noise_margin = epsilon * scalar_t{64};

    constexpr auto operator()(segment_t const& segment, scalar_t area, scalar_t error, int_t depth_limit,
        bool children_resolved, bool audit_requests_refinement = false) const noexcept -> refinement_decision_t
    {
        auto const current_width = segment.right - segment.left;
        auto const noise_floor = abs(area) * relative_noise_margin;
        auto const local_tolerance = max(segment.tolerance, noise_floor);
        auto const converged = !audit_requests_refinement && error <= local_tolerance;
        auto const structurally_limited
            = !converged && (segment.depth >= depth_limit || current_width <= min_width || !children_resolved);

        return {
            .refine = !converged && !structurally_limited,
            .refinement_limited = structurally_limited,
        };
    }
};

/// adaptively subdivides the contents of a segment stack
///
/// Each segment is refined before it is judged, even when the limits already forbid splitting it, because the refined
/// estimate is what gets accepted. A refinement failure propagates before anything is queued or appended for that
/// segment. The stack then still holds the remaining segments.
template <std::floating_point t_scalar_t, typename t_refinement_predicate_t, typename t_bisector_t,
    typename t_residual_audit_t>
struct subdivider_t
{
    using scalar_t = t_scalar_t;
    using refinement_predicate_t = t_refinement_predicate_t;
    using bisector_t = t_bisector_t;
    using residual_audit_t = t_residual_audit_t;

    [[no_unique_address]] refinement_predicate_t should_refine{};
    [[no_unique_address]] bisector_t bisect{};
    [[no_unique_address]] residual_audit_t audit_residual;

    /// \pre if mean_tolerance is present, it is finite and positive, and the integrand is monotone on each seed
    /// interval between its one-sided endpoints
    template <is_sampled_integral<scalar_t> integral_t>
    constexpr auto run(auto& stack, integral_t const& integral, auto& builder, int_t depth_limit,
        std::optional<scalar_t> mean_tolerance) const -> void
    {
        while (!stack.empty())
        {
            auto segment = std::move(stack.back());
            stack.pop_back();

            auto refinement = bisect(integral, segment);
            auto decision = should_refine(segment, refinement.refined_integral, refinement.refined_error, depth_limit,
                refinement.children_resolved, false);

            // Only audit an interval that the rule comparison would otherwise accept. If the audit requests
            // subdivision, apply the same structural limits without changing the measured quadrature error.
            if (mean_tolerance && !decision.refine && !decision.refinement_limited
                && audit_residual(integral, segment, refinement, *mean_tolerance))
            {
                decision = should_refine(segment, refinement.refined_integral, refinement.refined_error, depth_limit,
                    refinement.children_resolved, true);
            }

            if (decision)
            {
                // push right then left so left pops first
                stack.push_back(std::move(refinement.right));
                stack.push_back(std::move(refinement.left));
            }
            else
            {
                builder.append(refinement.right.right, refinement.refined_integral, refinement.refined_error,
                    decision.refinement_limited);
            }
        }
    }
};

} // namespace crv::quadrature::construction
