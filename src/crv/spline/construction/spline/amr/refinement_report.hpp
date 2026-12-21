// SPDX-License-Identifier: MIT

/// \file
/// \brief how refinement finished, and how well the result fits
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <algorithm>
#include <concepts>
#include <optional>
#include <utility>

namespace crv::spline {

/// why refinement finished with an interval
///
/// Each completed interval has exactly one outcome, the first in this order that applies. The outcomes after the first
/// two all exceed the effective tolerance and name what prevented another split. A full segment budget is an outcome
/// only for an interval that would otherwise have been split. It says nothing about an interval that fits.
enum class interval_outcome_t
{
    meets_requested_tolerance,

    // the error exceeds the requested tolerance, but is within the rounding-noise allowance
    meets_effective_tolerance,

    no_interior_midpoint,
    children_below_min_width,
    segment_budget_exhausted,
};

/// number of completed intervals with each outcome
struct interval_outcome_counts_t
{
    int_t meets_requested_tolerance = 0;
    int_t meets_effective_tolerance = 0;
    int_t no_interior_midpoint = 0;
    int_t children_below_min_width = 0;
    int_t segment_budget_exhausted = 0;

    constexpr auto add(interval_outcome_t outcome) noexcept -> void
    {
        switch (outcome)
        {
            case interval_outcome_t::meets_requested_tolerance: ++meets_requested_tolerance; break;
            case interval_outcome_t::meets_effective_tolerance: ++meets_effective_tolerance; break;
            case interval_outcome_t::no_interior_midpoint: ++no_interior_midpoint; break;
            case interval_outcome_t::children_below_min_width: ++children_below_min_width; break;
            case interval_outcome_t::segment_budget_exhausted: ++segment_budget_exhausted; break;
        }
    }

    constexpr auto above_effective_tolerance() const noexcept -> int_t
    {
        return no_interior_midpoint + children_below_min_width + segment_budget_exhausted;
    }

    constexpr auto total() const noexcept -> int_t
    {
        return meets_requested_tolerance + meets_effective_tolerance + above_effective_tolerance();
    }

    constexpr auto operator==(interval_outcome_counts_t const&) const noexcept -> bool = default;
};

/// largest sampled gain error of one completed interval, and the tolerance it was held to
template <std::floating_point scalar_t, is_fixed x_t> struct interval_error_t
{
    x_t left;
    x_t right;
    scalar_t metric_error; // unweighted
    scalar_t effective_tolerance;

    constexpr auto operator==(interval_error_t const&) const noexcept -> bool = default;
};

/// describes the completed intervals that exceed their effective tolerances
template <std::floating_point scalar_t, is_fixed x_t> struct tolerance_excess_t
{
    interval_error_t<scalar_t, x_t> worst;

    // smallest range that encloses every such interval; intervals between them may meet their tolerances
    x_t left;
    x_t right;

    constexpr auto operator==(tolerance_excess_t const&) const noexcept -> bool = default;
};

/// summarizes the completed intervals of one refinement
///
/// The refiner records each interval once, when it completes. A parent that is replaced by its children never
/// completes, so it is never recorded. The errors are the ones already measured for refinement. They are maxima over
/// sampled nodes, not bounds.
///
/// Intervals are ranked by unweighted error, not by its ratio to the effective tolerance, because a zero effective
/// tolerance has no ratio. Equal errors rank the leftmost interval first. Completed intervals do not overlap, so the
/// report does not depend on the order they complete in.
///
/// A report with no intervals has zero counts, and neither optional has a value. After that:
///
/// - max_error has a value once any interval is recorded.
/// - excess has a value once any interval above its effective tolerance is recorded. Its worst interval differs from
///   max_error when an interval with a larger error is within a larger rounding-noise allowance.
template <std::floating_point t_scalar_t, is_fixed t_x_t> struct refinement_report_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;
    using interval_error_t = interval_error_t<scalar_t, x_t>;
    using tolerance_excess_t = tolerance_excess_t<scalar_t, x_t>;

    scalar_t requested_tolerance;
    interval_outcome_counts_t counts{};
    std::optional<interval_error_t> max_error{};
    std::optional<tolerance_excess_t> excess{};

    /// adds one completed interval
    ///
    /// \pre the interval does not overlap any interval already recorded, and its error is not NaN
    constexpr auto record(interval_outcome_t outcome, interval_error_t const& error) noexcept -> void
    {
        counts.add(outcome);
        if (!max_error || is_worse(error, *max_error)) max_error = error;
        if (exceeds_effective_tolerance(outcome)) record_excess(error);
    }

    constexpr auto operator==(refinement_report_t const&) const noexcept -> bool = default;

private:
    static constexpr auto exceeds_effective_tolerance(interval_outcome_t outcome) noexcept -> bool
    {
        using enum interval_outcome_t;
        switch (outcome)
        {
            case meets_requested_tolerance:
            case meets_effective_tolerance: return false;
            case no_interior_midpoint:
            case children_below_min_width:
            case segment_budget_exhausted: return true;
        }
        std::unreachable();
    }

    static constexpr auto is_worse(interval_error_t const& candidate, interval_error_t const& incumbent) noexcept
        -> bool
    {
        if (candidate.metric_error != incumbent.metric_error) return candidate.metric_error > incumbent.metric_error;
        return candidate.left < incumbent.left;
    }

    constexpr auto record_excess(interval_error_t const& error) noexcept -> void
    {
        if (!excess)
        {
            excess = tolerance_excess_t{.worst = error, .left = error.left, .right = error.right};
            return;
        }

        if (is_worse(error, excess->worst)) excess->worst = error;
        excess->left = std::min(excess->left, error.left);
        excess->right = std::max(excess->right, error.right);
    }
};

} // namespace crv::spline
