// SPDX-License-Identifier: MIT

/// \file
/// \brief contract for partitions supplied to quadrature construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/ranges.hpp>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace crv::quadrature {

/// critical points that can be checked in order and then seeded in reverse
template <typename range_t, typename scalar_t>
concept critical_point_range = compatible_range<range_t, scalar_t> && std::ranges::bidirectional_range<range_t const>;

enum class partition_error_reason_t : uint8_t
{
    domain_end_not_finite,
    domain_end_not_positive,
    critical_point_not_finite,
    critical_point_outside_domain, // at or beyond either end
    critical_points_not_increasing, // equal to or below the previous point
};

/// describes a partition rejected before integration
///
/// The coordinate is the converted scalar that quadrature would have used. For a critical point, index is its
/// zero-based position in the supplied range. The domain end has no index, so index is zero for its reasons.
template <std::floating_point scalar_t> struct partition_error_t
{
    partition_error_reason_t reason;
    std::size_t index;
    scalar_t coordinate;

    constexpr auto operator==(partition_error_t const&) const noexcept -> bool = default;
};

/// reports a rejected partition to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using partition_exception_t = diagnostic_exception_t<partition_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(partition_error_reason_t reason) -> std::string_view
{
    using enum partition_error_reason_t;
    switch (reason)
    {
        case domain_end_not_finite: return "domain_end_not_finite";
        case domain_end_not_positive: return "domain_end_not_positive";
        case critical_point_not_finite: return "critical_point_not_finite";
        case critical_point_outside_domain: return "critical_point_outside_domain";
        case critical_points_not_increasing: return "critical_points_not_increasing";
    }
    std::unreachable();
}

/// supplies what() for partition_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(partition_error_t<scalar_t> const& diagnostic) -> std::string
{
    using enum partition_error_reason_t;
    switch (diagnostic.reason)
    {
        case domain_end_not_finite:
        case domain_end_not_positive:
            return std::format("quadrature partition rejected: {}; domain end {}", error_name(diagnostic.reason),
                diagnostic.coordinate);
        case critical_point_not_finite:
        case critical_point_outside_domain:
        case critical_points_not_increasing:
            return std::format("quadrature partition rejected: {}; critical point {} at index {}",
                error_name(diagnostic.reason), diagnostic.coordinate, diagnostic.index);
    }
    std::unreachable();
}

/// rejects a domain end that cannot bound a partition
///
/// Use this when the domain end is needed before the rest of the partition is checked.
///
/// \throws partition_exception_t<scalar_t> unless the domain end is finite and positive
template <std::floating_point scalar_t> constexpr auto require_domain_end(scalar_t domain_end) -> void
{
    using enum partition_error_reason_t;
    auto const reject = [domain_end] [[noreturn]] (partition_error_reason_t reason) {
        throw partition_exception_t<scalar_t>{
            partition_error_t<scalar_t>{.reason = reason, .index = 0, .coordinate = domain_end}};
    };

    if (!std::isfinite(domain_end)) reject(domain_end_not_finite);
    if (domain_end <= scalar_t{0}) reject(domain_end_not_positive);
}

} // namespace crv::quadrature
