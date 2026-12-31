// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/retained_target.hpp>
#include <crv/ui/graph_coordinates.hpp>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace crv::ui {

/// classifies failures that the graph finds itself, as opposed to those that the target reports
enum class graph_sample_error_t : uint8_t
{
    invalid_range,
    nonfinite_gain,
    nonfinite_differential_sensitivity,
};

/// describes a sample that the target returned but that cannot be drawn, or a range that cannot be sampled
template <typename scalar_t> struct graph_rejection_t
{
    graph_sample_error_t reason;
    std::optional<scalar_t> coordinate{}; // not present for a range

    auto operator==(graph_rejection_t const&) const -> bool = default;
};

/// describes why a graph has no samples
///
/// The target's own error is kept whole. Its coordinate can be a quadrature node, which is not a coordinate that the
/// graph asked for, so it must not be reported as one.
template <typename scalar_t> struct graph_sample_failure_t
{
    std::variant<graph_rejection_t<scalar_t>, pipeline::configuration::trace_sampling_error_t<scalar_t>> reason;

    auto operator==(graph_sample_failure_t const&) const -> bool = default;
};

/// owns the current graph sampling transaction and retains its buffers across updates
///
/// A missing result means that there is no completed sampling request. A successful result borrows the plot until the
/// next update or clear. Failures do not expose stale or partial samples. The point container determines the storage
/// format, so a renderer can consume the sampled points directly without conversion or copying.
template <typename scalar_t, typename points_t> class graph_sampler_t
{
public:
    /// traces of one target, sampled at the same coordinates
    ///
    /// Both are ratios of output speed to input speed, so they share an axis. The differential sensitivity can exceed
    /// any limit authored for the gain.
    struct plot_t
    {
        points_t gain_points;
        points_t differential_sensitivity_points;
    };
    using point_t = points_t::value_type;
    using rejection_t = graph_rejection_t<scalar_t>;
    using failure_t = graph_sample_failure_t<scalar_t>;
    using result_t = std::expected<plot_t const*, failure_t>;

    auto result() const noexcept -> std::optional<result_t>
    {
        if (!status_) return std::nullopt;
        if (!*status_) return std::unexpected{status_->error()};
        return &plot_;
    }

    auto clear() -> void
    {
        status_.reset();
        clear_points();
    }

    /// invalidates the previous result before sampling, and publishes only a complete plot or a failure
    ///
    /// The target is sampled once, with a batch of every coordinate that is both visible and assessed. If there are
    /// none, the plot is empty, and the target is not sampled.
    template <typename target_t> auto update(target_t const& target, graph_range_t<scalar_t> const& range) -> void
    {
        clear();
        auto status = sample(target, range);
        if (!status) clear_points();
        status_ = std::move(status);
    }

private:
    using status_t = std::expected<void, failure_t>;

    auto clear_points() -> void
    {
        plot_.gain_points.clear();
        plot_.differential_sensitivity_points.clear();
    }

    template <typename target_t> auto sample(target_t const& target, graph_range_t<scalar_t> const& range) -> status_t
    {
        auto const domain = graph_domain_t<scalar_t>{.first_query = target.first_query(), .end = target.domain_end()};
        if (!create_graph_coordinates(range, domain, coordinates_)) return reject(graph_sample_error_t::invalid_range);
        if (coordinates_.empty()) return {};

        auto const samples = target.sample_traces(std::span<scalar_t const>{coordinates_});
        if (!samples) return std::unexpected{failure_t{.reason = samples.error()}};
        assert(samples->size() == coordinates_.size() && "graph_sampler_t: target must return a sample per coordinate");
        return store(*samples);
    }

    // fills the retained buffers in the renderer's point format
    //
    // Targets report invalid results as failures. These checks cover one that does not, since a nonfinite point must
    // never reach the plot.
    auto store(auto const& samples) -> status_t
    {
        using enum graph_sample_error_t;
        auto const count = static_cast<typename points_t::size_type>(samples.size());
        plot_.gain_points.reserve(count);
        plot_.differential_sensitivity_points.reserve(count);
        for (auto index = std::size_t{0}; index < samples.size(); ++index)
        {
            auto const x = coordinates_[index];
            auto const& sample = samples[index];
            if (!std::isfinite(sample.gain)) return reject(nonfinite_gain, x);
            if (!std::isfinite(sample.differential_sensitivity)) return reject(nonfinite_differential_sensitivity, x);

            plot_.gain_points.push_back(point_t{x, sample.gain});
            plot_.differential_sensitivity_points.push_back(point_t{x, sample.differential_sensitivity});
        }
        return {};
    }

    static auto reject(graph_sample_error_t reason, std::optional<scalar_t> coordinate = std::nullopt) -> status_t
    {
        return std::unexpected{failure_t{.reason = rejection_t{.reason = reason, .coordinate = coordinate}}};
    }

    std::vector<scalar_t> coordinates_;
    plot_t plot_;
    std::optional<status_t> status_;
};

} // namespace crv::ui
