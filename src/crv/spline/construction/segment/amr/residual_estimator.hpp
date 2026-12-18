// SPDX-License-Identifier: MIT

/// \file
/// \brief estimates gain error between target and fixed approximation
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/spline/construction/curve_target_error.hpp>
#include <crv/spline/construction/residual_error.hpp>

namespace crv::spline {

/// max gain scale and error between target gain and final fixed approximant over a subdomain
template <std::floating_point scalar_t> struct residual_t
{
    scalar_t metric_error; // error measured using a metric
    scalar_t weighted_error; // metric_error weighted perceptually
    scalar_t scale; // absolute magnitude of primal

    constexpr auto operator==(residual_t const&) const noexcept -> bool = default;
};

/// estimates worst sampled gain error over a subdomain
///
/// Samples include both endpoints and the interior nodes from node_generator_t. error_metric_t measures each
/// target/approximant gap, and the largest error is scaled by the domain weight at the midpoint. Nodes are rounded in
/// local fixed geometry before either evaluation. The target receives the hosted scalar representation of the fixed
/// node, which may round at large coordinates.
///
/// Every dependency may be any type, so each result is admitted before the next step uses it. An invalid value would
/// otherwise disappear or spread: NaN compares false against the running maxima, and an infinite error would make
/// every comparison against the tolerance meaningless. Admission stops measurement, so nothing is evaluated after a
/// rejected value. In order:
///
/// - every standard node is admitted before anything is evaluated, because no sample coordinate exists for an invalid
///   node and the generator's output does not depend on the interval
/// - at each sample, the approximation is admitted before the target is evaluated, then the target gain, then the
///   metric
/// - the weight is admitted after every sample, then the weighted error
///
/// The admitted target gain bounds the scale, and admitted metric errors bound the maximum error, so the maxima need no
/// checks of their own. Exceptions from the target propagate unchanged.
///
/// \pre left <= midpoint <= right
/// \throws residual_exception_t<scalar_t, x_t> if a standard node is not strictly inside (0, 1), an approximation is
/// not finite, a metric error or the weight is not finite and nonnegative, or the weighted error overflows
/// \throws curve_target_exception_t<scalar_t> if the target returns a gain that is not finite
template <std::floating_point scalar_t, typename node_generator_t, typename error_metric_t, typename weight_function_t>
struct residual_estimator_t
{
    using residual_t = residual_t<scalar_t>;

    [[no_unique_address]] node_generator_t generate_nodes;
    error_metric_t measure_error;
    weight_function_t apply_weight;

    template <is_fixed x_t>
    constexpr auto operator()(auto const& target, auto const& approximant, x_t left, x_t midpoint, x_t right) const
        -> residual_t
    {
        using enum residual_error_reason_t;

        auto const width_fixed = right - left;
        auto const interval_width = from_fixed<scalar_t>(width_fixed);

        auto const& standard_nodes = generate_nodes();
        for (auto const standard_node : standard_nodes) require_standard_node(standard_node, left, right);

        // sample nodes and track largest scale/error
        auto max_residual = residual_t{};
        auto const sample = [&](x_t domain_node) {
            // measure target/approximant gain error
            auto const approximation = require_finite_measurement(
                approximant(domain_node), approximation_not_finite, left, right, domain_node);
            auto const coordinate = from_fixed<scalar_t>(domain_node);
            auto const target_gain
                = require_finite_result(target.gain(coordinate), curve_target_operation_t::gain, coordinate);
            auto const metric_error = require_nonnegative_measurement(
                measure_error(target_gain, approximation), metric_error_invalid, left, right, domain_node);

            // keep maxima
            max_residual.scale = max(max_residual.scale, abs(target_gain));
            max_residual.metric_error = max(max_residual.metric_error, metric_error);
        };

        // quantization can change endpoint values even when the floating interpolant matches them exactly
        sample(left);
        for (auto const standard_node : standard_nodes)
        {
            // round the local offset, keeping the node inside the closed fixed interval even if width rounded up
            //
            // The conversion is in range for every fixed format, so it needs no admission. In raw fixed units, let W be
            // the scalar width. If the scalar represents the width exactly, node * W < W rounds to at most W, which
            // fits. Otherwise, rounding the width can leave the storage range only by reaching 2^d, where d is the
            // number of value bits. Then node * 2^d is exact and at most 2^d - 2^(d - p) for scalar precision p. That
            // is an integer below 2^d, so it fits too.
            auto const offset = min(to_fixed<x_t>(standard_node * interval_width), width_fixed);
            auto const domain_node = left + offset;

            if (domain_node != left && domain_node != right) sample(domain_node);
        }
        sample(right);

        auto const weight = require_nonnegative_measurement(
            apply_weight(from_fixed<scalar_t>(midpoint)), weight_invalid, left, right, midpoint);
        max_residual.weighted_error = require_finite_measurement(
            max_residual.metric_error * weight, weighted_error_not_finite, left, right, midpoint);
        return max_residual;
    }
};

} // namespace crv::spline
