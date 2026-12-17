// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive quadrature segment refinement
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <crv/quadrature/integral.hpp>
#include <cmath>
#include <concepts>
#include <numeric>

namespace crv::quadrature::construction {

/// callable that refines a parent segment into two children and the parent's refined estimate
template <typename bisector_t, typename integral_t, typename scalar_t>
concept is_bisector = requires(bisector_t const& bisector, integral_t const& integral, segment_t<scalar_t> segment) {
    { bisector(integral, segment) } -> std::same_as<refinement_t<scalar_t>>;
};

/// bisects a parent segment into two children and the parent's level-N+1 estimate
///
/// Every area and error is checked before it is combined with another. Combining first could hide a bad value: max()
/// discards a NaN in its second argument. Finite operands are not enough either, because their sum or difference can
/// overflow.
///
/// The midpoint must lie strictly between the bounds. Between adjacent scalars it rounds to one of them. Splitting
/// there would give one child no width and repeat the parent as the other, so the subdivision difference would be zero
/// whatever the true error was. That is reported as a failure to assess the interval. A strict midpoint does not make
/// the assessment reliable: nodes of a narrow child can still share coordinates.
///
/// The child depth needs no check. Refinement stops at the depth limit, so a parent could only reach the largest int_t
/// after that many bisections.
struct bisector_t
{
    /// \throws adaptive_exception_t<scalar_t> if the parent has no interior midpoint, or if a child estimate or a
    /// combination of them is invalid
    template <std::floating_point scalar_t>
    constexpr auto operator()(quadrature::is_integral<scalar_t> auto const& integral,
        segment_t<scalar_t> const& parent) const -> refinement_t<scalar_t>
    {
        using enum adaptive_error_reason_t;
        auto const parent_midpoint = std::midpoint(parent.left, parent.right);
        auto const is_interior = parent_midpoint != parent.left && parent_midpoint != parent.right;
        require(is_interior, no_interior_midpoint, parent.left, parent.right);

        auto const child_tolerance = parent.tolerance / 2;
        auto const child_depth = parent.depth + 1;

        auto const left_rule_result = estimate_child(integral, parent.left, parent_midpoint);
        auto const right_rule_result = estimate_child(integral, parent_midpoint, parent.right);

        auto const refined_integral = left_rule_result.sum + right_rule_result.sum;
        require(std::isfinite(refined_integral), area_sum_not_finite, parent.left, parent.right);

        auto const quadrature_error = left_rule_result.error + right_rule_result.error;
        require(std::isfinite(quadrature_error), error_sum_not_finite, parent.left, parent.right);

        auto const subdivision_error = abs(refined_integral - parent.coarse_integral);
        require(std::isfinite(subdivision_error), area_difference_not_finite, parent.left, parent.right);

        auto const refined_error = max(quadrature_error, subdivision_error);

        // clang-format off
        return refinement_t<scalar_t>
        {
            .left = segment_t<scalar_t>
            {
                .left = parent.left,
                .right = parent_midpoint,
                .coarse_integral = left_rule_result.sum,
                .tolerance = child_tolerance,
                .depth = child_depth,
            },
            .right = segment_t<scalar_t>
            {
                .left = parent_midpoint,
                .right = parent.right,
                .coarse_integral = right_rule_result.sum,
                .tolerance = child_tolerance,
                .depth = child_depth,
            },
            .refined_integral = refined_integral,
            .refined_error = refined_error,
        };
        // clang-format on
    }

private:
    template <std::floating_point scalar_t, quadrature::is_integral<scalar_t> integral_t>
    static constexpr auto estimate_child(integral_t const& integral, scalar_t left, scalar_t right)
        -> integral_t::estimate_t
    {
        using enum adaptive_error_reason_t;
        auto const result = integral.estimate(left, right);
        require(std::isfinite(result.sum), child_area_not_finite, left, right);
        require(std::isfinite(result.error), child_error_not_finite, left, right);
        require(result.error >= scalar_t{0}, child_error_negative, left, right);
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
