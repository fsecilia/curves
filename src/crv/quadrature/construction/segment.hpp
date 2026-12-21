// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive quadrature segment types
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <concepts>

namespace crv::quadrature::construction {

/// interval plus its current rule estimate
///
/// coarse_integral is one rule evaluation over [left, right] and becomes the parent baseline on the next refinement. It
/// is finite and may have either sign. samples contains the evaluations that produced that baseline.
///
/// tolerance is this interval's share of the global tolerance. It is finite and nonnegative. Unlike the global
/// tolerance, it may round to zero; the refinement predicate can still accept error within rounding noise.
template <std::floating_point t_scalar_t> struct segment_t
{
    using scalar_t = t_scalar_t;

    scalar_t left;
    scalar_t right;
    scalar_t coarse_integral;
    scalar_t tolerance;
    int_t depth;
    samples_t<scalar_t> samples{};

    auto operator<=>(segment_t const&) const noexcept -> auto = default;
    auto operator==(segment_t const&) const noexcept -> bool = default;
};

/// result of refining a parent segment
///
/// left and right hold the child rule estimates. refined_integral is their sum, and refined_error is the resulting
/// parent error estimate. A bisector returns only finite values and a nonnegative error. Consumers rely on this and do
/// not check again.
///
/// children_resolved is true when the integral classifies both children's samples as resolved, so their coarse areas
/// can serve as baselines if they are refined in turn. It is not a statement about their accuracy.
template <std::floating_point t_scalar_t> struct refinement_t
{
    using scalar_t = t_scalar_t;
    using segment_t = construction::segment_t<scalar_t>;

    segment_t left;
    segment_t right;
    scalar_t refined_integral;
    scalar_t refined_error;
    bool children_resolved;

    auto operator<=>(refinement_t const&) const noexcept -> auto = default;
    auto operator==(refinement_t const&) const noexcept -> bool = default;
};

} // namespace crv::quadrature::construction
