// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for quadrature rules that cannot produce a valid result
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace crv::quadrature {

/// identifies the rule operation that failed
enum class rule_operation_t : uint8_t
{
    estimate,
    integrate,
    average,
};

/// classifies rule geometry and arithmetic that cannot be used
///
/// The reasons describe computed values. A nonfinite result does not prove that the exact integral or mean is
/// nonfinite, because intermediate sums can overflow first.
enum class rule_error_reason_t : uint8_t
{
    bound_not_finite,
    width_not_finite, // bounds are finite, but their difference overflows
    half_width_underflow, // bounds are distinct, but half their difference rounds to zero
    result_not_finite, // area or mean
    error_not_finite, // area is finite, but its error estimate is not
};

/// describes a rule evaluation that has no valid result
///
/// The bounds are the ones passed to the rule, so left exceeds right for a reversed interval. Rules check completed
/// sums rather than each sample, so the sample that caused a nonfinite result is not known.
template <std::floating_point scalar_t> struct rule_error_t
{
    rule_error_reason_t reason;
    rule_operation_t operation;
    scalar_t left;
    scalar_t right;

    constexpr auto operator==(rule_error_t const&) const noexcept -> bool = default;
};

/// reports a failed rule evaluation to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t> using rule_exception_t = diagnostic_exception_t<rule_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(rule_error_reason_t reason) -> std::string_view
{
    using enum rule_error_reason_t;
    switch (reason)
    {
        case bound_not_finite: return "bound_not_finite";
        case width_not_finite: return "width_not_finite";
        case half_width_underflow: return "half_width_underflow";
        case result_not_finite: return "result_not_finite";
        case error_not_finite: return "error_not_finite";
    }
    std::unreachable();
}

/// names the operation in untranslated diagnostics
constexpr auto operation_name(rule_operation_t operation) -> std::string_view
{
    using enum rule_operation_t;
    switch (operation)
    {
        case estimate: return "estimate";
        case integrate: return "integrate";
        case average: return "average";
    }
    std::unreachable();
}

/// supplies what() for rule_exception_t
template <std::floating_point scalar_t> auto diagnostic_message(rule_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("quadrature {} failed: {} over [{}, {}]", operation_name(diagnostic.operation),
        error_name(diagnostic.reason), diagnostic.left, diagnostic.right);
}

} // namespace crv::quadrature
