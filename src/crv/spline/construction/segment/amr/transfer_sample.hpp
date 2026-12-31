// SPDX-License-Identifier: MIT

/// \file
/// \brief explicit transfer sampling used by Hermite construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/target/curve_target_error.hpp>
#include <cassert>
#include <concepts>

namespace crv::spline {

template <typename y_t> struct function_sample_t;

template <std::floating_point t_y_t> struct function_sample_t<t_y_t>
{
    using y_t = t_y_t;
    using scalar_t = y_t;

    scalar_t x;
    y_t y;

    auto operator==(function_sample_t const& src) const noexcept -> bool = default;
};

template <std::floating_point t_scalar_t> struct function_sample_t<jet_t<t_scalar_t>>
{
    using scalar_t = t_scalar_t;
    using y_t = jet_t<scalar_t>;

    scalar_t x;
    y_t y;

    auto operator==(function_sample_t const& src) const noexcept -> bool = default;
};

/// samples the transfer view explicitly for Hermite knot construction
///
/// Only a finite sample is returned. The target may be any type, so its result is admitted here even though the
/// project's own targets already guarantee it. A sample that has been returned needs no further check when it is
/// reused.
///
/// Exceptions from the target propagate unchanged.
///
/// \pre x is finite, as every coordinate converted from fixed point is
/// \throws target::curve_target_exception_t<scalar_t> if the target returns a result that is not finite
template <typename target_t, std::floating_point scalar_t>
constexpr auto sample_transfer(target_t const& target, scalar_t x) -> function_sample_t<scalar_t>
{
    assert(isfinite(x) && "sample_transfer: input must be finite");
    return {
        .x = x, .y = target::require_finite_result(target.transfer(x), target::curve_target_operation_t::transfer, x)};
}

/// samples the transfer view and its derivative
///
/// \pre x and its tangent are finite
/// \throws target::curve_target_exception_t<scalar_t> if the target returns a primal or tangent that is not finite
template <typename target_t, std::floating_point scalar_t>
constexpr auto sample_transfer(target_t const& target, jet_t<scalar_t> x) -> function_sample_t<jet_t<scalar_t>>
{
    assert(isfinite(x) && "sample_transfer: input must be finite");
    return {.x = x.f,
        .y = target::require_finite_result(target.transfer(x), target::curve_target_operation_t::transfer_jet, x.f)};
}

} // namespace crv::spline
