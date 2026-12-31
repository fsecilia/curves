// SPDX-License-Identifier: MIT

/// \file
/// \brief chooses where to sample a target for the visible part of a graph
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <vector>

namespace crv::ui {

/// horizontal span of a graph, and the number of samples to spread across it
template <std::floating_point scalar_t> struct graph_range_t
{
    scalar_t left;
    scalar_t width;
    int_t sample_count;
};

/// coordinates at which a target was assessed, which are zero and [first_query, end]
template <std::floating_point scalar_t> struct graph_domain_t
{
    scalar_t first_query; // zero if every positive coordinate was assessed
    scalar_t end;
};

/// replaces coordinates with every one to sample, in increasing order, and none that the target would reject
///
/// Samples lie halfway between the steps of a lattice anchored at zero, so panning moves the view over the samples
/// rather than moving the samples along the curve. The first sample is the last one at or before the left edge, so a
/// trace reaches that edge.
///
/// The domain can end inside the range, or just outside of it. An end replaces the samples that it cuts off, so a trace
/// reaches the end exactly and never passes it. Positive coordinates before the first query are left out, not moved.
///
/// Only the visible part of the domain matters. The rest of the range is ignored, however far it extends. A range that
/// does not overlap the domain is valid, and has no coordinates.
///
/// \returns false, with no coordinates, if the range is invalid, or if its samples are too close together to tell apart
/// \pre 0 <= domain.first_query < domain.end, and both are finite
template <std::floating_point scalar_t>
[[nodiscard]] auto create_graph_coordinates(graph_range_t<scalar_t> const& range,
    graph_domain_t<scalar_t> const& domain, std::vector<scalar_t>& coordinates) -> bool
{
    coordinates.clear();

    auto const [left, width, sample_count] = range;
    if (sample_count <= 0 || !std::isfinite(left) || !std::isfinite(width) || width <= scalar_t{0}) return false;

    auto const right = left + width;
    auto const step = width / static_cast<scalar_t>(sample_count);
    if (!std::isfinite(right) || !std::isfinite(step) || step <= scalar_t{0}) return false;

    if (right < scalar_t{0} || domain.end < left) return true;

    // Only positive samples have an index, and only up to the end of the domain. The scalar must hold each index and
    // its half step exactly, or neighboring samples can round to the same coordinate.
    auto const first = std::floor(left / step - scalar_t{0.5});
    auto const last = std::ceil(std::min(right, domain.end) / step - scalar_t{0.5});
    static constexpr auto index_bits
        = std::min(std::numeric_limits<int_t>::digits, std::numeric_limits<scalar_t>::digits - 1);
    auto const index_limit = std::ldexp(scalar_t{1}, index_bits);
    if (first >= index_limit || last >= index_limit) return false;

    auto const first_index = static_cast<int_t>(std::max(first, scalar_t{0}));
    auto const last_index = static_cast<int_t>(std::max(last, scalar_t{0}));
    auto const count = std::max(last_index - first_index, int_t{0});
    coordinates.reserve(static_cast<std::size_t>(count) + 2);

    if (first < scalar_t{0}) coordinates.push_back(scalar_t{0});

    auto previous = scalar_t{0};
    for (auto index = first_index; index < last_index; ++index)
    {
        auto const coordinate = step * (static_cast<scalar_t>(index) + scalar_t{0.5});
        if (!(coordinate > previous)) // a subnormal step can still round
        {
            coordinates.clear();
            return false;
        }
        previous = coordinate;

        if (coordinate < domain.first_query) continue;
        if (coordinate >= domain.end) break;
        coordinates.push_back(coordinate);
    }

    if (domain.end <= right) coordinates.push_back(domain.end);
    return true;
}

} // namespace crv::ui
