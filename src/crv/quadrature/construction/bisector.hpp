// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive quadrature segment refinement
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/construction/assessable_interval.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <cmath>
#include <concepts>
#include <numeric>
#include <utility>

namespace crv::quadrature::construction {

/// callable that refines a parent segment into two children and the parent's refined estimate
template <typename bisector_t, typename integral_t, typename scalar_t>
concept is_bisector
    = requires(bisector_t const& bisector, integral_t const& integral, segment_for_t<integral_t, scalar_t> segment) {
          { bisector(integral, segment) } -> std::same_as<basic_refinement_t<segment_for_t<integral_t, scalar_t>>>;
      };

/// bisects a parent segment into two children and the parent's level-N+1 estimate
///
/// Every area and error is checked before it is combined with another. Combining first could hide a bad value: max()
/// discards a NaN in its second argument. Finite operands are not enough either, because their sum or difference can
/// overflow.
///
/// The parent must be assessable before either child is estimated: its midpoint must lie strictly between the bounds,
/// and the integral must classify its samples as resolved. See require_assessable(). Otherwise the parent's coarse
/// area is not a usable baseline, and the failure is reported over the parent.
///
/// A resolved parent can still have unresolved children. Both children are estimated anyway, with the usual checks, and
/// their sum is the refined area. The refined error is the larger of their embedded errors and their discrepancy from
/// the parent's coarse area. The parent's resolved samples give that discrepancy an independent baseline, and the
/// children's embedded errors can only raise it. Neither is an error bound. children_resolved records whether both
/// children could serve as baselines in turn; it says nothing about whether their estimates met any tolerance.
///
/// The child depth needs no check. Refinement stops at the depth limit, so a parent could only reach the largest int_t
/// after that many bisections.
struct bisector_t
{
    /// \throws adaptive_exception_t<scalar_t> if the parent has no interior midpoint or unresolved geometry, or if a
    /// child estimate or a combination of them is invalid
    template <std::floating_point scalar_t, typename samples_t, is_construction_integral<scalar_t> integral_t>
        requires std::same_as<basic_segment_t<scalar_t, samples_t>, segment_for_t<integral_t, scalar_t>>
    constexpr auto operator()(integral_t const& integral, basic_segment_t<scalar_t, samples_t> const& parent) const
        -> basic_refinement_t<basic_segment_t<scalar_t, samples_t>>
    {
        using segment_t = basic_segment_t<scalar_t, samples_t>;
        using refinement_t = basic_refinement_t<segment_t>;
        using enum adaptive_error_reason_t;
        require_assessable(integral, parent.left, parent.right);

        auto const parent_midpoint = std::midpoint(parent.left, parent.right);
        auto const left_resolved = integral.resolves(parent.left, parent_midpoint);
        auto const right_resolved = integral.resolves(parent_midpoint, parent.right);

        auto const child_tolerance = parent.tolerance / 2;
        auto const child_depth = parent.depth + 1;

        auto left_rule_result = estimate_child(integral, parent.left, parent_midpoint);
        auto right_rule_result = estimate_child(integral, parent_midpoint, parent.right);

        auto const refined_integral = left_rule_result.estimate.sum + right_rule_result.estimate.sum;
        require(std::isfinite(refined_integral), area_sum_not_finite, parent.left, parent.right);

        auto const quadrature_error = left_rule_result.estimate.error + right_rule_result.estimate.error;
        require(std::isfinite(quadrature_error), error_sum_not_finite, parent.left, parent.right);

        auto const subdivision_error = abs(refined_integral - parent.coarse_integral);
        require(std::isfinite(subdivision_error), area_difference_not_finite, parent.left, parent.right);

        auto const refined_error = max(quadrature_error, subdivision_error);

        // clang-format off
        return refinement_t
        {
            .left = segment_t
            {
                .left = parent.left,
                .right = parent_midpoint,
                .coarse_integral = left_rule_result.estimate.sum,
                .tolerance = child_tolerance,
                .depth = child_depth,
                .samples = std::move(left_rule_result.samples),
            },
            .right = segment_t
            {
                .left = parent_midpoint,
                .right = parent.right,
                .coarse_integral = right_rule_result.estimate.sum,
                .tolerance = child_tolerance,
                .depth = child_depth,
                .samples = std::move(right_rule_result.samples),
            },
            .refined_integral = refined_integral,
            .refined_error = refined_error,
            .children_resolved = left_resolved && right_resolved,
        };
        // clang-format on
    }

private:
    template <std::floating_point scalar_t, is_construction_integral<scalar_t> integral_t>
    static constexpr auto estimate_child(integral_t const& integral, scalar_t left, scalar_t right)
        -> primary_estimate_for_t<integral_t, scalar_t>
    {
        using enum adaptive_error_reason_t;
        auto result = primary_estimate(integral, left, right);
        require(std::isfinite(result.estimate.sum), child_area_not_finite, left, right);
        require(std::isfinite(result.estimate.error), child_error_not_finite, left, right);
        require(result.estimate.error >= scalar_t{0}, child_error_negative, left, right);
        return result;
    }

    template <std::floating_point scalar_t>
    static constexpr auto require(bool valid, adaptive_error_reason_t reason, scalar_t left, scalar_t right) -> void
    {
        if (valid) return;
        throw adaptive_exception_t<scalar_t>{
            adaptive_error_t<scalar_t>{.reason = reason, .left = left, .right = right}};
    }
};

} // namespace crv::quadrature::construction
