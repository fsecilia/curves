// SPDX-License-Identifier: MIT

/// \file
/// \brief contract for partitions supplied to quadrature construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ranges.hpp>
#include <concepts>
#include <cstddef>
#include <ranges>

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

/// reports a partition rejected before integration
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

} // namespace crv::quadrature
