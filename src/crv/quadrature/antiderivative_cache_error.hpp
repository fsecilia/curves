// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for accepted segments that cannot extend an antiderivative cache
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

/// classifies segments that an antiderivative cache cannot retain
///
/// The first group rejects the segment itself. The production subdivider supplies only valid segments, so only a
/// substituted one can cause these.
///
/// The second group rejects running totals. Segments that are each finite can still add up to something that is not. As
/// with rule errors, this does not prove that the exact total is nonfinite.
enum class antiderivative_cache_error_reason_t : uint8_t
{
    boundary_not_finite,
    boundary_not_increasing, // equal to or below the previous boundary
    area_not_finite,
    error_not_finite,
    error_negative,

    area_total_not_finite,
    error_total_not_finite,
};

/// describes the segment that could not be added to a cache
///
/// The bounds are those of the segment: the last retained boundary and the rejected one. A running total covers
/// everything from the origin through right, so the segment that overflowed it may itself be ordinary.
template <std::floating_point scalar_t> struct antiderivative_cache_error_t
{
    antiderivative_cache_error_reason_t reason;
    scalar_t left;
    scalar_t right;

    constexpr auto operator==(antiderivative_cache_error_t const&) const noexcept -> bool = default;
};

/// reports a failed cache construction to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using antiderivative_cache_exception_t = diagnostic_exception_t<antiderivative_cache_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(antiderivative_cache_error_reason_t reason) -> std::string_view
{
    using enum antiderivative_cache_error_reason_t;
    switch (reason)
    {
        case boundary_not_finite: return "boundary_not_finite";
        case boundary_not_increasing: return "boundary_not_increasing";
        case area_not_finite: return "area_not_finite";
        case error_not_finite: return "error_not_finite";
        case error_negative: return "error_negative";
        case area_total_not_finite: return "area_total_not_finite";
        case error_total_not_finite: return "error_total_not_finite";
    }
    std::unreachable();
}

/// supplies what() for antiderivative_cache_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(antiderivative_cache_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("antiderivative cache construction failed: {} at segment [{}, {}]",
        error_name(diagnostic.reason), diagnostic.left, diagnostic.right);
}

} // namespace crv::quadrature
