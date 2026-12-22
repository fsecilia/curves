// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for arguments rejected by adaptive quadrature construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <concepts>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace crv::quadrature {

enum class adaptive_argument_error_reason_t : uint8_t
{
    tolerance_not_finite,
    tolerance_not_positive,
    depth_limit_negative,
    mean_tolerance_not_finite,
    mean_tolerance_not_positive,
    first_query_not_finite,
    first_query_not_positive,
    first_query_outside_domain, // at or past the domain end
};

/// describes refinement limits rejected before integration
///
/// Records the arguments as received, whichever was rejected. The partition has its own diagnostic,
/// partition_error_t.
template <std::floating_point scalar_t> struct adaptive_argument_error_t
{
    adaptive_argument_error_reason_t reason;
    scalar_t tolerance;
    int_t depth_limit;
    std::optional<scalar_t> mean_tolerance{};
    std::optional<scalar_t> first_query{};

    constexpr auto operator==(adaptive_argument_error_t const&) const noexcept -> bool = default;
};

/// reports rejected refinement limits to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using adaptive_argument_exception_t = diagnostic_exception_t<adaptive_argument_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(adaptive_argument_error_reason_t reason) -> std::string_view
{
    using enum adaptive_argument_error_reason_t;
    switch (reason)
    {
        case tolerance_not_finite: return "tolerance_not_finite";
        case tolerance_not_positive: return "tolerance_not_positive";
        case depth_limit_negative: return "depth_limit_negative";
        case mean_tolerance_not_finite: return "mean_tolerance_not_finite";
        case mean_tolerance_not_positive: return "mean_tolerance_not_positive";
        case first_query_not_finite: return "first_query_not_finite";
        case first_query_not_positive: return "first_query_not_positive";
        case first_query_outside_domain: return "first_query_outside_domain";
    }
    std::unreachable();
}

/// supplies what() for adaptive_argument_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(adaptive_argument_error_t<scalar_t> const& diagnostic) -> std::string
{
    auto message = std::format("adaptive quadrature rejected: {}; tolerance {}, depth limit {}",
        error_name(diagnostic.reason), diagnostic.tolerance, diagnostic.depth_limit);
    if (diagnostic.mean_tolerance) message += std::format(", mean integrand tolerance {}", *diagnostic.mean_tolerance);
    if (diagnostic.first_query) message += std::format(", first query {}", *diagnostic.first_query);
    return message;
}

} // namespace crv::quadrature
