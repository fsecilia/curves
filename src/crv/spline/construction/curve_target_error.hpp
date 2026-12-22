// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for spline targets that cannot produce a finite gain or transfer
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/jet/jet.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace crv::spline {

/// identifies the target quantity that was requested
enum class curve_target_operation_t : uint8_t
{
    gain,
    gain_jet,
    transfer,
    transfer_jet,
};

/// identifies the value that was rejected
///
/// A nonfinite result describes the computation. It does not prove that the exact result is singular or out of range,
/// because an intermediate step can overflow first. For example, the two terms of the product rule can overflow with
/// opposite signs even though their exact sum is small.
enum class curve_target_error_reason_t : uint8_t
{
    input_tangent_not_finite, // rejected before anything is evaluated
    primal_not_finite, // the result itself, for a scalar operation
    tangent_not_finite,
    coordinate_before_first_query, // positive, but where construction never assessed the mean
};

/// describes a target evaluation that has no usable result
///
/// The coordinate is the one requested. Failures inside the authored curve or its antiderivative are reported by their
/// own diagnostics, which know more about what happened.
template <std::floating_point scalar_t> struct curve_target_error_t
{
    curve_target_error_reason_t reason;
    curve_target_operation_t operation;
    scalar_t coordinate;

    constexpr auto operator==(curve_target_error_t const&) const noexcept -> bool = default;
};

/// reports a failed target evaluation to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using curve_target_exception_t = diagnostic_exception_t<curve_target_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(curve_target_error_reason_t reason) -> std::string_view
{
    using enum curve_target_error_reason_t;
    switch (reason)
    {
        case input_tangent_not_finite: return "input_tangent_not_finite";
        case primal_not_finite: return "primal_not_finite";
        case tangent_not_finite: return "tangent_not_finite";
        case coordinate_before_first_query: return "coordinate_before_first_query";
    }
    std::unreachable();
}

/// names the operation in untranslated diagnostics
constexpr auto operation_name(curve_target_operation_t operation) -> std::string_view
{
    using enum curve_target_operation_t;
    switch (operation)
    {
        case gain: return "gain";
        case gain_jet: return "gain jet";
        case transfer: return "transfer";
        case transfer_jet: return "transfer jet";
    }
    std::unreachable();
}

/// supplies what() for curve_target_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(curve_target_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("curve target {} failed: {} at {}", operation_name(diagnostic.operation),
        error_name(diagnostic.reason), diagnostic.coordinate);
}

/// throws curve_target_exception_t unless a value belonging to a target evaluation is finite
template <std::floating_point scalar_t>
constexpr auto require_finite(
    scalar_t value, curve_target_error_reason_t reason, curve_target_operation_t operation, scalar_t coordinate) -> void
{
    if (std::isfinite(value)) return;
    throw curve_target_exception_t<scalar_t>{
        curve_target_error_t<scalar_t>{.reason = reason, .operation = operation, .coordinate = coordinate}};
}

/// returns a finite target result unchanged, or throws curve_target_exception_t
///
/// Only finiteness is required. Negative gains and signed or zero tangents are ordinary results.
template <std::floating_point scalar_t>
constexpr auto require_finite_result(scalar_t result, curve_target_operation_t operation, scalar_t coordinate)
    -> scalar_t
{
    require_finite(result, curve_target_error_reason_t::primal_not_finite, operation, coordinate);
    return result;
}

/// returns a finite target result unchanged, or throws curve_target_exception_t
///
/// An invalid primal is reported in preference to an invalid tangent.
template <std::floating_point scalar_t>
constexpr auto require_finite_result(jet_t<scalar_t> result, curve_target_operation_t operation, scalar_t coordinate)
    -> jet_t<scalar_t>
{
    require_finite(primal(result), curve_target_error_reason_t::primal_not_finite, operation, coordinate);
    require_finite(tangent(result), curve_target_error_reason_t::tangent_not_finite, operation, coordinate);
    return result;
}

} // namespace crv::spline
