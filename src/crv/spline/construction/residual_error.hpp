// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for residual measurements that have no valid result
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace crv::spline {

/// identifies the rejected value, in the order measurement and publication produce them
///
/// A nonfinite result describes the computation. It does not prove that the exact quantity is out of range, because
/// finite operands can overflow. For example, the L_1 distance between two finite gains of opposite sign can overflow.
enum class residual_error_reason_t : uint8_t
{
    standard_node_invalid, // node generator output is not strictly inside (0, 1); no sample coordinate exists yet
    approximation_not_finite, // approximant at a sample
    metric_error_invalid, // metric at a sample is not finite or is negative
    weight_invalid, // weight at the midpoint is not finite or is negative
    weighted_error_not_finite, // product of the valid maximum metric error and the valid weight overflowed
    published_metric_error_invalid, // estimator result offered to an interval is not finite or is negative
    published_weighted_error_invalid,
    published_scale_invalid,
};

/// describes a residual measurement or publication that has no valid result
///
/// The interval is the exact fixed interval being measured. The sample is the exact fixed coordinate where the value
/// was produced: an endpoint or snapped interior node for per-sample values, and the midpoint for the weight and the
/// weighted error. It is absent for a standard node, which is rejected before it is placed in the interval, and for a
/// published field, which summarizes every sample. The rejected value is kept for display; a NaN value makes two
/// otherwise equal diagnostics compare unequal.
template <std::floating_point t_scalar_t, is_fixed t_x_t> struct residual_error_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;

    residual_error_reason_t reason;
    x_t left;
    x_t right;
    std::optional<x_t> sample;
    scalar_t value;

    constexpr auto operator==(residual_error_t const&) const noexcept -> bool = default;
};

/// reports a failed residual measurement or publication to hosted consumers
///
/// Handlers match on the exact scalar and fixed types.
template <std::floating_point scalar_t, is_fixed x_t>
using residual_exception_t = diagnostic_exception_t<residual_error_t<scalar_t, x_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(residual_error_reason_t reason) -> std::string_view
{
    using enum residual_error_reason_t;
    switch (reason)
    {
        case standard_node_invalid: return "standard_node_invalid";
        case approximation_not_finite: return "approximation_not_finite";
        case metric_error_invalid: return "metric_error_invalid";
        case weight_invalid: return "weight_invalid";
        case weighted_error_not_finite: return "weighted_error_not_finite";
        case published_metric_error_invalid: return "published_metric_error_invalid";
        case published_weighted_error_invalid: return "published_weighted_error_invalid";
        case published_scale_invalid: return "published_scale_invalid";
    }
    std::unreachable();
}

/// supplies what() for residual_exception_t
///
/// Raw fixed values come first because distinct coordinates can round to the same scalar.
template <std::floating_point scalar_t, is_fixed x_t>
auto diagnostic_message(residual_error_t<scalar_t, x_t> const& diagnostic) -> std::string
{
    auto const sample = diagnostic.sample
        ? std::format(" at {} ({})", diagnostic.sample->value, from_fixed<scalar_t>(*diagnostic.sample))
        : std::string{};
    return std::format("residual measurement failed: {} value {}{} over [{} ({}), {} ({})]",
        error_name(diagnostic.reason), diagnostic.value, sample, diagnostic.left.value,
        from_fixed<scalar_t>(diagnostic.left), diagnostic.right.value, from_fixed<scalar_t>(diagnostic.right));
}

/// throws residual_exception_t unless a standard node lies strictly inside (0, 1)
///
/// NaN and both infinities fail the comparison, so one test covers every invalid value.
template <std::floating_point scalar_t, is_fixed x_t>
constexpr auto require_standard_node(scalar_t node, x_t left, x_t right) -> void
{
    if (scalar_t{0} < node && node < scalar_t{1}) return;
    throw residual_exception_t<scalar_t, x_t>{
        residual_error_t<scalar_t, x_t>{.reason = residual_error_reason_t::standard_node_invalid,
            .left = left,
            .right = right,
            .sample = std::nullopt,
            .value = node}};
}

/// returns a finite measured value unchanged, or throws residual_exception_t
///
/// Sign is not checked. Gains, and therefore approximations, may be negative or zero.
template <std::floating_point scalar_t, is_fixed x_t>
constexpr auto require_finite_measurement(scalar_t value, residual_error_reason_t reason, x_t left, x_t right,
    std::type_identity_t<std::optional<x_t>> sample) -> scalar_t
{
    if (std::isfinite(value)) return value;
    throw residual_exception_t<scalar_t, x_t>{residual_error_t<scalar_t, x_t>{
        .reason = reason, .left = left, .right = right, .sample = sample, .value = value}};
}

/// returns a finite nonnegative measured value unchanged, or throws residual_exception_t
///
/// Zero is valid. NaN fails the comparison with zero.
///
/// The sample does not take part in deduction, so a plain coordinate converts to it.
template <std::floating_point scalar_t, is_fixed x_t>
constexpr auto require_nonnegative_measurement(scalar_t value, residual_error_reason_t reason, x_t left, x_t right,
    std::type_identity_t<std::optional<x_t>> sample) -> scalar_t
{
    if (value >= scalar_t{0} && std::isfinite(value)) return value;
    throw residual_exception_t<scalar_t, x_t>{residual_error_t<scalar_t, x_t>{
        .reason = reason, .left = left, .right = right, .sample = sample, .value = value}};
}

} // namespace crv::spline
