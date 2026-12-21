// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/compensated_accumulator.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <expected>
#include <span>
#include <utility>
#include <vector>

namespace crv::quadrature::construction {

enum class interpolant_error_t
{
    insufficient_samples,
    sample_not_finite,
    positions_not_increasing,
    width_not_finite,
    weight_not_representable,
    value_scale_not_representable,
    coordinate_not_finite,
    coordinate_outside_domain,
    evaluation_not_representable,
};

// interpolates the actual samples of an interval using the second barycentric formula
//
// This is a local model of the integrand, not an error bound. The samples must have finite, strictly increasing
// coordinates and finite values. A failure to construct or evaluate the model is reported separately from any integral
// estimate. The caller may refine an interval if its model cannot be represented.
template <std::floating_point t_scalar_t> class barycentric_interpolant_t
{
public:
    using scalar_t = t_scalar_t;
    using sample_t = construction::sample_t<scalar_t>;

    struct node_t
    {
        sample_t sample;
        scalar_t centered_value;
        scalar_t weight;
    };

    /// takes nodes whose interpolation data has already been computed
    ///
    /// \pre at least two nodes, with finite sample positions and values
    /// \pre positions strictly increase and the difference between the outermost positions is finite
    /// \pre exponent is the frexp exponent of the largest absolute sample value (zero for all-zero values)
    /// \pre each sample value can be scaled by 2^(-exponent) without loss
    /// \pre reference is the first sample value scaled by 2^(-exponent)
    /// \pre each centered_value is the corresponding scaled sample value minus reference
    /// \pre weights are finite, nonzero barycentric weights (reciprocal products of node differences),
    ///      normalized by their largest absolute weight
    constexpr barycentric_interpolant_t(std::vector<node_t> nodes, scalar_t reference, int exponent) noexcept
        : nodes_{std::move(nodes)}, reference_{reference}, exponent_{exponent}
    {}

    // evaluates within the sampled domain, returning a node's value exactly at that node
    [[nodiscard]] constexpr auto operator()(scalar_t position) const noexcept
        -> std::expected<scalar_t, interpolant_error_t>
    {
        using enum interpolant_error_t;
        if (!std::isfinite(position)) return std::unexpected{coordinate_not_finite};
        if (position < nodes_.front().sample.position || nodes_.back().sample.position < position)
        {
            return std::unexpected{coordinate_outside_domain};
        }

        // A common scale cancels in the barycentric quotient. Use the distance to the nearest node, rather than the
        // interval width, so evaluating one representable step from a node does not overflow a reciprocal distance.
        auto distance = abs(position - nodes_.front().sample.position);
        for (auto const& node : nodes_)
        {
            if (position == node.sample.position) return node.sample.value;
            distance = std::min(distance, abs(position - node.sample.position));
        }

        auto numerator = compensated_accumulator_t<scalar_t>{};
        auto denominator = compensated_accumulator_t<scalar_t>{};
        for (auto const& node : nodes_)
        {
            auto const term = node.weight * (distance / (position - node.sample.position));
            numerator += term * node.centered_value;
            denominator += term;
        }
        if (!isfinite(numerator) || !isfinite(denominator) || denominator.sum == scalar_t{0})
        {
            return std::unexpected{evaluation_not_representable};
        }

        auto const value = std::ldexp(reference_ + numerator.sum / denominator.sum, exponent_);
        if (!std::isfinite(value)) return std::unexpected{evaluation_not_representable};
        return value;
    }

private:
    std::vector<node_t> nodes_;
    scalar_t reference_;
    int exponent_;
};

// constructs a valid barycentric interpolant from ordered samples
template <std::floating_point t_scalar_t> struct barycentric_interpolant_factory_t
{
    using scalar_t = t_scalar_t;
    using interpolant_t = barycentric_interpolant_t<scalar_t>;
    using sample_t = interpolant_t::sample_t;
    using node_t = interpolant_t::node_t;
    using result_t = std::expected<interpolant_t, interpolant_error_t>;

    // computes normalized weights and a centered, power-of-two-scaled value for each node
    [[nodiscard]] constexpr auto operator()(std::span<sample_t const> samples) const -> result_t
    {
        using enum interpolant_error_t;
        if (samples.size() < 2) return std::unexpected{insufficient_samples};

        auto max_value = scalar_t{0};
        for (auto i = std::size_t{0}; i < samples.size(); ++i)
        {
            auto const& sample = samples[i];
            if (!std::isfinite(sample.position) || !std::isfinite(sample.value))
            {
                return std::unexpected{sample_not_finite};
            }
            if (i != 0 && !(samples[i - 1].position < sample.position))
            {
                return std::unexpected{positions_not_increasing};
            }
            max_value = std::max(max_value, abs(sample.value));
        }

        auto const width = samples.back().position - samples.front().position;
        if (!std::isfinite(width)) return std::unexpected{width_not_finite};

        // Scale by an exact power of two before subtracting the reference value. Otherwise finite values on
        // opposite sides of zero can have an unrepresentable difference.
        auto exponent = int{};
        static_cast<void>(std::frexp(max_value, &exponent));
        auto const reference = std::ldexp(samples.front().value, -exponent);

        auto nodes = std::vector<node_t>{};
        nodes.reserve(samples.size());
        auto max_weight = scalar_t{0};
        for (auto const& sample : samples)
        {
            auto product = scalar_t{1};
            for (auto const& other : samples)
            {
                if (sample.position != other.position) { product *= (sample.position - other.position) / width; }
            }

            // A reciprocal product that overflowed or underflowed cannot define a usable model.
            if (product == scalar_t{0}) return std::unexpected{weight_not_representable};
            auto const weight = scalar_t{1} / product;
            if (!std::isfinite(weight) || weight == scalar_t{0}) return std::unexpected{weight_not_representable};

            auto const scaled = std::ldexp(sample.value, -exponent);
            if (std::ldexp(scaled, exponent) != sample.value) { return std::unexpected{value_scale_not_representable}; }

            nodes.push_back({sample, scaled - reference, weight});
            max_weight = std::max(max_weight, abs(weight));
        }

        for (auto& node : nodes)
        {
            node.weight /= max_weight;
            if (node.weight == scalar_t{0}) return std::unexpected{weight_not_representable};
        }

        return interpolant_t{std::move(nodes), reference, exponent};
    }
};

} // namespace crv::quadrature::construction
