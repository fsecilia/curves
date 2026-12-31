// SPDX-License-Identifier: MIT

/// \file
/// \brief critical points of a target to fixed-point spline knots
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <algorithm>
#include <cassert>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace crv::spline {

enum class fixed_domain_end_error_reason_t : uint8_t
{
    not_representable, // rounded value is outside the fixed range
    rounds_to_zero,
};

/// describes a domain end that has no usable fixed-point value
template <std::floating_point scalar_t> struct fixed_domain_end_error_t
{
    fixed_domain_end_error_reason_t reason;
    scalar_t domain_end;

    constexpr auto operator==(fixed_domain_end_error_t const&) const noexcept -> bool = default;
};

/// reports a rejected domain end to hosted callers
template <std::floating_point scalar_t>
using fixed_domain_end_exception_t = diagnostic_exception_t<fixed_domain_end_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(fixed_domain_end_error_reason_t reason) -> std::string_view
{
    using enum fixed_domain_end_error_reason_t;
    switch (reason)
    {
        case not_representable: return "not_representable";
        case rounds_to_zero: return "rounds_to_zero";
    }
    std::unreachable();
}

/// supplies what() for fixed_domain_end_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(fixed_domain_end_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("fixed domain end {} rejected: {}", diagnostic.domain_end, error_name(diagnostic.reason));
}

/// rounds critical points to distinct fixed coordinates strictly inside the fixed domain
///
/// The domain end need not lie on the fixed grid. The spline ends at its nearest fixed value, so a point can be inside
/// the scalar domain and still round onto either end of the fixed one. Such a point is dropped, because the spline
/// already has a knot there. Every other point is kept, however close it is to the next, because spline construction
/// accepts intervals one quantum wide.
///
/// \pre the points are in order and strictly inside (0, domain_end), and domain_end is positive
/// \throws fixed_domain_end_exception_t<scalar_t> before any conversion if the domain end has no positive fixed value
template <is_fixed x_t, std::floating_point scalar_t>
auto create_spline_partition(std::vector<scalar_t> const& critical_points, scalar_t domain_end) -> std::vector<x_t>
{
    using enum fixed_domain_end_error_reason_t;
    auto const reject = [domain_end] [[noreturn]] (fixed_domain_end_error_reason_t reason) {
        throw fixed_domain_end_exception_t<scalar_t>{
            fixed_domain_end_error_t<scalar_t>{.reason = reason, .domain_end = domain_end}};
    };

    assert(!(domain_end <= scalar_t{0}) && "create_spline_partition: domain end must be positive");
    if (!fixed_converter_t<x_t>{}.is_representable(domain_end)) reject(not_representable);
    auto const fixed_domain_end = to_fixed<x_t>(domain_end);
    if (fixed_domain_end == x_t{}) reject(rounds_to_zero);

    auto result = std::vector<x_t>{};
    result.reserve(critical_points.size());
    for (auto const point : critical_points)
    {
        // rounding is monotonic, so a point inside a representable domain is representable too
        auto const fixed_point = to_fixed<x_t>(point);
        if (x_t{} < fixed_point && fixed_point < fixed_domain_end) result.push_back(fixed_point);
    }
    auto const duplicates = std::ranges::unique(result);
    result.erase(duplicates.begin(), duplicates.end());
    return result;
}

} // namespace crv::spline
