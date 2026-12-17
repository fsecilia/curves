// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for gain tolerances that give no usable quadrature tolerance
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace crv::spline {

enum class gain_tolerance_error_reason_t : uint8_t
{
    gain_tolerance_not_finite,
    gain_tolerance_not_positive,
    integral_tolerance_not_finite, // both factors are valid, but their product overflows
    integral_tolerance_rounds_to_zero, // both factors are valid, but their product underflows
};

/// describes a gain tolerance that cannot be converted to an integral tolerance
template <std::floating_point scalar_t> struct gain_tolerance_error_t
{
    gain_tolerance_error_reason_t reason;
    scalar_t domain_end;
    scalar_t gain_tolerance;

    constexpr auto operator==(gain_tolerance_error_t const&) const noexcept -> bool = default;
};

/// reports a rejected gain tolerance to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using gain_tolerance_exception_t = diagnostic_exception_t<gain_tolerance_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(gain_tolerance_error_reason_t reason) -> std::string_view
{
    using enum gain_tolerance_error_reason_t;
    switch (reason)
    {
        case gain_tolerance_not_finite: return "gain_tolerance_not_finite";
        case gain_tolerance_not_positive: return "gain_tolerance_not_positive";
        case integral_tolerance_not_finite: return "integral_tolerance_not_finite";
        case integral_tolerance_rounds_to_zero: return "integral_tolerance_rounds_to_zero";
    }
    std::unreachable();
}

/// supplies what() for gain_tolerance_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(gain_tolerance_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("gain tolerance {} rejected for domain end {}: {}", diagnostic.gain_tolerance,
        diagnostic.domain_end, error_name(diagnostic.reason));
}

} // namespace crv::spline
