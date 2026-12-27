// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive subdivision loop
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <concepts>
#include <limits>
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
/// subdivision, refinement is structurally limited at the depth limit or when either child is unresolved. Unresolved
/// children cannot serve as baselines for another level, so the refined area is accepted with its error and the limit
/// is reported.
///
/// There is no separate minimum width. Children are resolved if the rule can tell its samples apart, which it decides
/// from their actual coordinates. A fixed width can only approximate that, because representable scalars are closer
/// together near 0. One suited to the far end of the domain would stop refinement near 0 while plenty of coordinates
/// remain.
template <typename t_scalar_t> struct refinement_predicate_t
{
    using scalar_t = t_scalar_t;

    static constexpr auto epsilon = std::numeric_limits<scalar_t>::epsilon();
    static constexpr auto relative_noise_margin = epsilon * scalar_t{64};

    /// applies an error allowance supplied by the caller
    ///
    /// \pre allowance is finite and nonnegative
    constexpr auto decide(auto const& segment, scalar_t allowance, scalar_t error, int_t depth_limit,
        bool children_resolved, bool audit_requests_refinement) const noexcept -> refinement_decision_t
    {
        auto const converged = !audit_requests_refinement && error <= allowance;
        auto const structurally_limited = !converged && (segment.depth >= depth_limit || !children_resolved);

        return {
            .refine = !converged && !structurally_limited,
            .refinement_limited = structurally_limited,
        };
    }

    /// allows the segment's tolerance or noise relative to its area
    constexpr auto operator()(auto const& segment, scalar_t area, scalar_t error, int_t depth_limit,
        bool children_resolved) const noexcept -> refinement_decision_t
    {
        auto const allowance = max(segment.tolerance, abs(area) * relative_noise_margin);
        return decide(segment, allowance, error, depth_limit, children_resolved, false);
    }

    // supplies the refinement predicate to the subdivision loop
    constexpr auto operator()(auto const&, auto const& segment, auto const& refinement,
        int_t depth_limit) const noexcept -> refinement_decision_t
    {
        return (*this)(
            segment, refinement.refined_integral, refinement.refined_error, depth_limit, refinement.children_resolved);
    }
};

/// adaptively subdivides the contents of a segment stack
///
/// Each segment is refined before it is judged, even when the limits already forbid splitting it, because the refined
/// estimate is what gets accepted. A refinement failure propagates before anything is queued or appended for that
/// segment. The stack then still holds the remaining segments.
///
/// The depth limit bounds each branch, but not the number of branches. The assessment limit bounds the whole
/// construction, so refinement that never settles still ends. Once it is reached, no more segments are split. The ones
/// left are assessed once each and accepted as they are, which costs at most one more assessment for each seed and for
/// each level of depth. A segment that would have been split is reported as limited.
///
/// Segments are refined from left to right, so the ones left are the rightmost, and they may be wide. The limit is
/// unlimited unless the composition root supplies one.
template <typename t_segment_t, typename t_refinement_policy_t, typename t_bisector_t> struct subdivider_t
{
    using segment_t = t_segment_t;
    using scalar_t = segment_t::scalar_t;
    using refinement_policy_t = t_refinement_policy_t;
    using bisector_t = t_bisector_t;

    [[no_unique_address]] refinement_policy_t should_refine;
    [[no_unique_address]] bisector_t bisect;
    int_t assessment_limit = std::numeric_limits<int_t>::max();

    /// \pre assessment_limit is nonnegative
    template <is_construction_integral<scalar_t> integral_t, typename... refinement_args_t>
        requires std::same_as<segment_t, segment_for_t<integral_t, scalar_t>>
    constexpr auto run(auto& stack, integral_t const& integral, auto& builder, int_t depth_limit,
        refinement_args_t const&... refinement_args) const -> void
    {
        auto assessments = int_t{0};
        while (!stack.empty())
        {
            ++assessments;
            auto const splitting_permitted = assessments <= assessment_limit;

            auto segment = std::move(stack.back());
            stack.pop_back();

            auto refinement = bisect(integral, segment);
            auto const decision = should_refine(integral, segment, refinement, depth_limit, refinement_args...);

            if (decision && splitting_permitted)
            {
                // push right then left so left pops first
                stack.push_back(std::move(refinement.right));
                stack.push_back(std::move(refinement.left));
            }
            else
            {
                builder.append(refinement.right.right, refinement.refined_integral, refinement.refined_error,
                    decision.refinement_limited || decision.refine);
            }
        }
    }
};

} // namespace crv::quadrature::construction
