// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/domain.hpp>
#include <concepts>
#include <limits>
#include <numbers>
#include <vector>

namespace crv {

/// identifies an authored nonnegative, nondecreasing curve
///
/// \invariant Valid curve objects are nonnegative and nondecreasing throughout input_domain() by construction.
/// Consumers can rely on it without runtime monotonicity checks.
template <typename curve_t, typename real_t>
concept is_curve = std::floating_point<real_t> && requires(curve_t const& curve, real_t x) {
    typename curve_t::scalar_t;
    requires std::same_as<typename curve_t::scalar_t, real_t>;
    { curve(x) } -> std::convertible_to<real_t>;
    { curve.input_domain() } -> std::same_as<model::input_domain_t<real_t>>;
    { curve.critical_points() } -> std::same_as<std::vector<real_t>>;
};

/// largest absolute error that a caller of evaluate_log() may leave in log(x), where x is a finite positive scalar
///
/// An absolute error in log(x) is a relative error in x. It is larger than epsilon because log(x) is a sum of terms
/// that can cancel. No finite positive scalar has a logarithm larger in magnitude than R, the magnitude of the smallest
/// subnormal's. The known callers add log(input scale), log(release width), and the logarithm of a release. The first 2
/// are each within R. When the sum is too, the third is within 3R, apart from terms that are negligible beside it.
/// Rounding it or a partial sum therefore costs at most 1.5*R*epsilon. There are at most 10 such roundings, for a total
/// of 15*R*epsilon.
template <std::floating_point real_t>
inline constexpr auto log_coordinate_error_bound = real_t{16} * std::numbers::ln2_v<real_t>
    * static_cast<real_t>(std::numeric_limits<real_t>::digits - std::numeric_limits<real_t>::min_exponent)
    * std::numeric_limits<real_t>::epsilon();

/// identifies a curve that can evaluate from the logarithm of its input
///
/// A curve can change materially where x is too small to represent. How far below that depends on its parameters: a
/// small power, or a small scale that divides x. A caller that knows log(x) directly can supply it through
/// evaluate_log(). A jet carries log(x) and d(log x).
///
/// \invariant evaluate_log(log(x)) is what operator() gives for x, to rounding error, including where x is not
/// representable. log(x) is itself rounded, so this can only hold up to the curve's own response to that much relative
/// change in x. The caller keeps the error in log(x) within log_coordinate_error_bound. A curve must not replace a
/// small x with 0. Near a singularity, the response has no limit, and the curve must return NaN where the error could
/// take more than half of the digits.
template <typename curve_t, typename real_t>
concept is_log_native_curve = is_curve<curve_t, real_t> && requires(curve_t const& curve, real_t x, jet_t<real_t> jet) {
    { curve.evaluate_log(x) } -> std::same_as<real_t>;
    { curve.evaluate_log(jet) } -> std::same_as<jet_t<real_t>>;
};

} // namespace crv
