// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for segment polynomials whose floating construction is not finite
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/polynomial.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace crv::spline {

/// identifies the construction stage whose result was rejected, in the order the stages run
///
/// A nonfinite result describes the computation. It does not prove that the exact polynomial is out of range, because
/// an intermediate step can overflow first. For example, the Hermite coefficients of a straight line can overflow
/// before their large terms cancel.
enum class segment_polynomial_error_reason_t : uint8_t
{
    left_tangent_not_finite, // dT/dx * width at the left endpoint
    right_tangent_not_finite, // dT/dx * width at the right endpoint
    normalized_coefficient_not_finite, // cubic in t = (x - left) / width
    local_coefficient_not_finite, // cubic in u = x - left
};

/// describes an interval whose polynomial could not be computed
///
/// This differs from spline_construction_error_t, which reports a finite polynomial that has no fixed encoding.
/// Subdividing can recover from that. It is not a remedy for arithmetic that failed.
template <std::floating_point t_scalar_t, is_fixed t_x_t> struct segment_polynomial_error_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;

    segment_polynomial_error_reason_t reason;
    std::optional<int_t> degree; // power of the rejected coefficient's term; absent for a tangent
    x_t left;
    x_t right;

    constexpr auto operator==(segment_polynomial_error_t const&) const noexcept -> bool = default;
};

/// reports a failed polynomial construction to hosted consumers
///
/// Handlers match on the exact scalar and fixed types.
template <std::floating_point scalar_t, is_fixed x_t>
using segment_polynomial_exception_t = diagnostic_exception_t<segment_polynomial_error_t<scalar_t, x_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(segment_polynomial_error_reason_t reason) -> std::string_view
{
    using enum segment_polynomial_error_reason_t;
    switch (reason)
    {
        case left_tangent_not_finite: return "left_tangent_not_finite";
        case right_tangent_not_finite: return "right_tangent_not_finite";
        case normalized_coefficient_not_finite: return "normalized_coefficient_not_finite";
        case local_coefficient_not_finite: return "local_coefficient_not_finite";
    }
    std::unreachable();
}

/// supplies what() for segment_polynomial_exception_t
///
/// Raw fixed values come first because distinct endpoints can round to the same scalar.
template <std::floating_point scalar_t, is_fixed x_t>
auto diagnostic_message(segment_polynomial_error_t<scalar_t, x_t> const& diagnostic) -> std::string
{
    auto const degree = diagnostic.degree ? std::format(" at degree {}", *diagnostic.degree) : std::string{};
    return std::format("segment polynomial failed: {}{} over [{} ({}), {} ({})]", error_name(diagnostic.reason), degree,
        diagnostic.left.value, from_fixed<scalar_t>(diagnostic.left), diagnostic.right.value,
        from_fixed<scalar_t>(diagnostic.right));
}

/// throws segment_polynomial_exception_t unless both normalized endpoint tangents are finite
///
/// An invalid left tangent is reported in preference to an invalid right tangent.
template <std::floating_point scalar_t, is_fixed x_t>
constexpr auto require_finite_tangents(scalar_t left_tangent, scalar_t right_tangent, x_t left, x_t right) -> void
{
    using enum segment_polynomial_error_reason_t;
    auto const require = [=](scalar_t tangent, segment_polynomial_error_reason_t reason) {
        if (std::isfinite(tangent)) return;
        throw segment_polynomial_exception_t<scalar_t, x_t>{segment_polynomial_error_t<scalar_t, x_t>{
            .reason = reason, .degree = std::nullopt, .left = left, .right = right}};
    };
    require(left_tangent, left_tangent_not_finite);
    require(right_tangent, right_tangent_not_finite);
}

/// throws segment_polynomial_exception_t unless every coefficient is finite
///
/// The invalid coefficient of highest degree is reported. Coefficients that a later stage does not read are checked
/// too, because their failure still means the polynomial was not computed.
template <std::floating_point scalar_t, is_fixed x_t>
constexpr auto require_finite_coefficients(
    cubic_t<scalar_t> const& cubic, segment_polynomial_error_reason_t reason, x_t left, x_t right) -> void
{
    auto degree = int_t{cubic_t<scalar_t>::degree};
    for (auto const coefficient : cubic)
    {
        if (!std::isfinite(coefficient))
        {
            throw segment_polynomial_exception_t<scalar_t, x_t>{segment_polynomial_error_t<scalar_t, x_t>{
                .reason = reason, .degree = degree, .left = left, .right = right}};
        }
        --degree;
    }
}

} // namespace crv::spline
