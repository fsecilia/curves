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
#include <cassert>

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
/// target/approximant gap, and the largest error is scaled by the domain weight. Nodes are rounded in local fixed
/// geometry before either evaluation. The target receives the hosted scalar representation of the fixed node,
/// which may round at large coordinates.
///
/// The target may be any type, so its gain is admitted before it reaches the metric. A NaN gain could otherwise
/// disappear, because it compares false against the running maxima. Exceptions from the target propagate unchanged.
///
/// \pre node_generator_t yields standard nodes in (0, 1)
/// \pre error_metric_t assigns only nonnegative values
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
        auto const width_fixed = right - left;
        auto const interval_width = from_fixed<scalar_t>(width_fixed);

        // sample nodes and track largest scale/error
        auto max_residual = residual_t{};
        auto const sample = [&](x_t domain_node) {
            // measure target/approximant gain error
            auto const approximation = approximant(domain_node);
            auto const coordinate = from_fixed<scalar_t>(domain_node);
            auto const target_gain
                = require_finite_result(target.gain(coordinate), curve_target_operation_t::gain, coordinate);
            auto const metric_error = measure_error(target_gain, approximation);

            assert(metric_error >= scalar_t{0} && "metrics must assign nonnegative values");

            // keep maxima
            max_residual.scale = max(max_residual.scale, abs(target_gain));
            max_residual.metric_error = max(max_residual.metric_error, metric_error);
        };

        // quantization can change endpoint values even when the floating interpolant matches them exactly
        sample(left);
        for (auto const standard_node : generate_nodes())
        {
            assert(scalar_t{0} < standard_node && standard_node < scalar_t{1} && "nodes must be in (0, 1)");

            // round the local offset, keeping the node inside the closed fixed interval even if width rounded up
            auto const offset = min(to_fixed<x_t>(standard_node * interval_width), width_fixed);
            auto const domain_node = left + offset;

            if (domain_node != left && domain_node != right) sample(domain_node);
        }
        sample(right);

        auto const weight = apply_weight(from_fixed<scalar_t>(midpoint));
        max_residual.weighted_error = max_residual.metric_error * weight;
        return max_residual;
    }
};

} // namespace crv::spline
