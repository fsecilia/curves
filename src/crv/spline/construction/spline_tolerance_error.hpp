// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for spline convergence tolerances that cannot be compared against
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace crv::spline {

/// identifies why a spline tolerance was rejected
enum class spline_tolerance_error_reason_t : uint8_t
{
    not_finite,
    negative,
};

/// describes a spline convergence tolerance that is not finite and nonnegative
///
/// This is the AMR convergence tolerance on unweighted gain error. Zero is valid and leaves only the rounding-noise
/// allowance. It is distinct from the strictly positive sensitivity quadrature gain tolerance in
/// target::gain_tolerance_error_t.
template <std::floating_point scalar_t> struct spline_tolerance_error_t
{
    spline_tolerance_error_reason_t reason;
    scalar_t tolerance;

    constexpr auto operator==(spline_tolerance_error_t const&) const noexcept -> bool = default;
};

/// reports a rejected spline tolerance to hosted consumers
///
/// Handlers match on the exact scalar type. Production tolerances are policy constants proven valid at compile time, so
/// this is not a compilation error.
template <std::floating_point scalar_t>
using spline_tolerance_exception_t = diagnostic_exception_t<spline_tolerance_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(spline_tolerance_error_reason_t reason) -> std::string_view
{
    using enum spline_tolerance_error_reason_t;
    switch (reason)
    {
        case not_finite: return "not_finite";
        case negative: return "negative";
    }
    std::unreachable();
}

/// supplies what() for spline_tolerance_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(spline_tolerance_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("spline tolerance {} rejected: {}", diagnostic.tolerance, error_name(diagnostic.reason));
}

/// returns a finite nonnegative tolerance unchanged, or throws spline_tolerance_exception_t
///
/// A nonfinite tolerance is reported in preference to a negative one, so negative infinity is not_finite. Negative zero
/// compares equal to zero and is valid. In a constant expression, the throw makes an invalid tolerance a compile error.
template <std::floating_point scalar_t> constexpr auto admit_spline_tolerance(scalar_t tolerance) -> scalar_t
{
    using enum spline_tolerance_error_reason_t;
    auto const reject = [tolerance] [[noreturn]] (spline_tolerance_error_reason_t reason) {
        throw spline_tolerance_exception_t<scalar_t>{
            spline_tolerance_error_t<scalar_t>{.reason = reason, .tolerance = tolerance}};
    };

    if (!std::isfinite(tolerance)) reject(not_finite);
    if (tolerance < scalar_t{0}) reject(negative);
    return tolerance;
}

} // namespace crv::spline
