// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostic for nonfinite critical points
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <vector>

namespace crv::shaping {

enum class critical_point_error_reason_t : uint8_t
{
    nan,
    positive_infinity,
    negative_infinity,
};

/// identifies the sequence that held an invalid critical point
enum class critical_point_origin_t : uint8_t
{
    curve, // points of the complete curve, as seen by its consumer
    nested, // points of the curve inside a shaping wrapper, before mapping
    structural, // points contributed by a shaping transform
    transformed, // nested points after mapping to the wrapper's input
};

/// identifies an invalid critical point by its origin and zero-based index in that sequence
///
/// A transformed point keeps the index of the nested point it came from.
struct critical_point_error_t
{
    critical_point_error_reason_t reason;
    critical_point_origin_t origin;
    std::size_t index;

    constexpr auto operator==(critical_point_error_t const&) const noexcept -> bool = default;
};

/// throws critical_point_error_t if a critical point is not finite
template <std::floating_point scalar_t>
auto require_finite_critical_point(scalar_t point, critical_point_origin_t origin, std::size_t index) -> void
{
    using enum critical_point_error_reason_t;

    if (std::isfinite(point)) return;
    auto const reason = std::isnan(point) ? nan : (std::signbit(point) ? negative_infinity : positive_infinity);
    throw critical_point_error_t{.reason = reason, .origin = origin, .index = index};
}

/// throws critical_point_error_t for the first critical point that is not finite
template <std::floating_point scalar_t>
auto require_finite_critical_points(std::vector<scalar_t> const& points, critical_point_origin_t origin) -> void
{
    for (auto index = std::size_t{}; index < points.size(); ++index)
    {
        require_finite_critical_point(points[index], origin, index);
    }
}

} // namespace crv::shaping
