// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for antiderivative queries that cannot produce a valid result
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

/// identifies the query that failed
enum class antiderivative_operation_t : uint8_t
{
    integral, // F(x)
    jet, // F(x) and its tangent
    derivative,
    mean,
};

/// classifies queries that have no usable result
///
/// The first group rejects arguments before anything is evaluated.
///
/// The second group rejects computed values. A nonfinite one does not prove that the exact value is nonfinite, because
/// an intermediate step can overflow first. For example, a mean can fail when the prefix and residual means have
/// opposite signs and their difference overflows, even though the mean lies between them.
enum class antiderivative_error_reason_t : uint8_t
{
    coordinate_not_finite,
    coordinate_outside_domain,
    input_tangent_not_finite,

    integral_not_finite, // cached prefix plus residual integral
    integrand_not_finite, // evaluated directly at the coordinate
    tangent_not_finite, // integrand times input tangent
    prefix_mean_not_finite, // cached prefix divided by its boundary
    mean_not_finite, // residual mean, alone or blended with the prefix mean
};

/// describes a query that has no valid result
///
/// The coordinate is the one queried. Failures inside the rule or integrand are reported by their own diagnostics,
/// which know more about where they happened.
template <std::floating_point scalar_t> struct antiderivative_error_t
{
    antiderivative_error_reason_t reason;
    antiderivative_operation_t operation;
    scalar_t coordinate;

    constexpr auto operator==(antiderivative_error_t const&) const noexcept -> bool = default;
};

/// reports a failed query to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using antiderivative_exception_t = diagnostic_exception_t<antiderivative_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(antiderivative_error_reason_t reason) -> std::string_view
{
    using enum antiderivative_error_reason_t;
    switch (reason)
    {
        case coordinate_not_finite: return "coordinate_not_finite";
        case coordinate_outside_domain: return "coordinate_outside_domain";
        case input_tangent_not_finite: return "input_tangent_not_finite";
        case integral_not_finite: return "integral_not_finite";
        case integrand_not_finite: return "integrand_not_finite";
        case tangent_not_finite: return "tangent_not_finite";
        case prefix_mean_not_finite: return "prefix_mean_not_finite";
        case mean_not_finite: return "mean_not_finite";
    }
    std::unreachable();
}

/// names the operation in untranslated diagnostics
constexpr auto operation_name(antiderivative_operation_t operation) -> std::string_view
{
    using enum antiderivative_operation_t;
    switch (operation)
    {
        case integral: return "integral";
        case jet: return "jet";
        case derivative: return "derivative";
        case mean: return "mean";
    }
    std::unreachable();
}

/// supplies what() for antiderivative_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(antiderivative_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("antiderivative {} failed: {} at {}", operation_name(diagnostic.operation),
        error_name(diagnostic.reason), diagnostic.coordinate);
}

} // namespace crv::quadrature
