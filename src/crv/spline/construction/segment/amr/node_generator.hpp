// SPDX-License-Identifier: MIT

/// \file
/// \brief chooses where to sample a curve
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <array>

namespace crv::spline {

/// generates evenly spaced nodes in (0, 1), excluding the endpoints
///
/// The residual estimator samples the endpoints separately because quantization can change their values.
///
/// The Hermite cubic matches the target at both ends of a segment, so its gain error vanishes there and peaks in the
/// interior. Clustering nodes near the ends, as Chebyshev nodes do, spends samples where that error is smallest. Away
/// from the origin the leading error term peaks at the center, which only an odd sample_count includes.
template <typename scalar_t, int_t sample_count> struct node_generator_t
{
    static_assert(sample_count > 1, "must have at least 2 nodes to form an interval");

    using nodes_t = std::array<scalar_t, sample_count>;

    static constexpr auto nodes = []() noexcept -> nodes_t {
        auto result = nodes_t{};
        for (auto sample = 0; sample < sample_count; ++sample)
        {
            result[sample] = static_cast<scalar_t>(sample + 1) / static_cast<scalar_t>(sample_count + 1);
        }
        return result;
    }();

    constexpr auto operator()() const noexcept -> nodes_t const& { return nodes; }
};

} // namespace crv::spline
