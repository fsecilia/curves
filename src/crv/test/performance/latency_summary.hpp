// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <vector>

namespace crv::performance {

using duration_t = std::chrono::nanoseconds;

/// describes repeated measurements of one operation
struct latency_summary_t
{
    int_t sample_count = 0;
    duration_t median{};
    duration_t max{};

    constexpr auto operator==(latency_summary_t const&) const noexcept -> bool = default;
};

/// summarizes samples in any order
///
/// The median of an even count is the midpoint of the middle pair, rounded toward zero.
///
/// \pre samples is not empty
constexpr auto summarize_latency(std::vector<duration_t> samples) -> latency_summary_t
{
    assert(!samples.empty() && "summarize_latency: samples must not be empty");

    std::ranges::sort(samples);
    auto const upper = samples.size() / 2;
    auto const lower = (samples.size() - 1) / 2;
    return {
        .sample_count = static_cast<int_t>(samples.size()),
        .median = samples[lower] + (samples[upper] - samples[lower]) / 2,
        .max = samples.back(),
    };
}

} // namespace crv::performance
