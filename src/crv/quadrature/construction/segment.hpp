// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive quadrature segment types
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <concepts>
#include <type_traits>

namespace crv::quadrature::construction {

/// interval plus its current rule estimate
///
/// coarse_integral is one rule evaluation over [left, right] and becomes the parent baseline on the next refinement. It
/// is finite and may have either sign. The sampled path retains the evaluations that produced that baseline.
/// Without sample recording, the segment has empty observation storage, with no vector or allocation.
///
/// tolerance is this interval's share of the global tolerance. It is finite and nonnegative. Unlike the global
/// tolerance, it may round to zero; the refinement predicate can still accept error within rounding noise.
template <std::floating_point t_scalar_t, typename t_samples_t> struct basic_segment_t
{
    using scalar_t = t_scalar_t;
    using samples_t = t_samples_t;

    scalar_t left;
    scalar_t right;
    scalar_t coarse_integral;
    scalar_t tolerance;
    int_t depth;
    [[no_unique_address]] samples_t samples{};

    auto operator<=>(basic_segment_t const&) const noexcept -> auto = default;
    auto operator==(basic_segment_t const&) const noexcept -> bool = default;
};

template <std::floating_point scalar_t> using segment_t = basic_segment_t<scalar_t, no_samples_t>;
template <std::floating_point scalar_t> using sampled_segment_t = basic_segment_t<scalar_t, samples_t<scalar_t>>;

template <typename integral_t, std::floating_point scalar_t>
using segment_for_t
    = std::conditional_t<is_sampled_integral<integral_t, scalar_t>, sampled_segment_t<scalar_t>, segment_t<scalar_t>>;

/// result of refining a parent segment
///
/// left and right hold the child rule estimates. refined_integral is their sum, and refined_error is the resulting
/// parent error estimate. A bisector returns only finite values and a nonnegative error. Consumers rely on this and do
/// not check again.
///
/// children_resolved is true when the integral classifies both children's samples as resolved, so their coarse areas
/// can serve as baselines if they are refined in turn. It is not a statement about their accuracy.
template <typename t_segment_t> struct basic_refinement_t
{
    using segment_t = t_segment_t;
    using scalar_t = segment_t::scalar_t;

    segment_t left;
    segment_t right;
    scalar_t refined_integral;
    scalar_t refined_error;
    bool children_resolved;

    auto operator<=>(basic_refinement_t const&) const noexcept -> auto = default;
    auto operator==(basic_refinement_t const&) const noexcept -> bool = default;
};

template <std::floating_point scalar_t> using refinement_t = basic_refinement_t<segment_t<scalar_t>>;
template <std::floating_point scalar_t> using sampled_refinement_t = basic_refinement_t<sampled_segment_t<scalar_t>>;

} // namespace crv::quadrature::construction
