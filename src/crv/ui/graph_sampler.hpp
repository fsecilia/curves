// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <algorithm>
#include <cmath>
#include <expected>
#include <limits>
#include <optional>
#include <variant>

namespace crv::ui {

// distinguishes rejected graph samples from diagnostics thrown by the evaluator
enum class graph_sample_error_t : uint8_t
{
    invalid_range,
    nonfinite_primal,
    nonfinite_tangent,
};

// retains the failure source and the sample input when known
template <typename scalar_t> struct graph_sample_failure_t
{
    std::variant<shaping::curve_evaluation_error_t, graph_sample_error_t> reason;
    std::optional<scalar_t> coordinate;

    auto operator==(graph_sample_failure_t const&) const -> bool = default;
};

// owns the current graph sampling transaction and retains the point buffers across updates
//
// A missing result means that there is no completed sampling request. A successful result borrows the plot until
// the next update or clear. Failures do not expose stale or partial samples. The point container determines the
// storage format, so a renderer can consume the sampled points directly without conversion or copying.
template <typename scalar_t, typename points_t> class graph_sampler_t
{
public:
    struct plot_t
    {
        points_t function_points;
        points_t derivative_points;
    };
    using point_t = points_t::value_type;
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

    // invalidates the previous result before sampling, and publishes only a complete plot or a failure
    template <typename curve_t>
    auto update(curve_t const& curve, scalar_t left, scalar_t width, int_t sample_count) -> void
    {
        clear();
        auto status = sample(curve, left, width, sample_count);
        if (!status) clear_points();
        status_ = status;
    }

private:
    using status_t = std::expected<void, failure_t>;

    auto clear_points() -> void
    {
        plot_.function_points.clear();
        plot_.derivative_points.clear();
    }

    // fills the retained buffers in the renderer's point format
    template <typename curve_t>
    auto sample(curve_t const& curve, scalar_t left, scalar_t width, int_t sample_count) -> status_t
    {
        auto const invalid_range = std::unexpected{failure_t{graph_sample_error_t::invalid_range, std::nullopt}};
        if (sample_count <= 0 || !std::isfinite(left) || !std::isfinite(width) || width <= scalar_t{0})
        {
            return invalid_range;
        }

        auto const step = width / static_cast<scalar_t>(sample_count);
        if (!std::isfinite(step) || step <= scalar_t{0}) return invalid_range;

        // Retain the half-step lattice anchored at zero, including the samples just outside the visible interval.
        auto const first = std::max(std::floor(left / step - scalar_t{0.5}), scalar_t{0});
        auto const last = std::max(std::ceil((left + width) / step - scalar_t{0.5}), scalar_t{0});
        auto const index_limit = std::ldexp(scalar_t{1}, std::numeric_limits<int_t>::digits);
        if (!std::isfinite(first) || !std::isfinite(last) || first >= index_limit || last >= index_limit)
        {
            return invalid_range;
        }

        auto const first_index = static_cast<int_t>(first);
        auto const last_index = static_cast<int_t>(last);
        auto const count = static_cast<typename points_t::size_type>(std::max(last_index - first_index, int_t{0}));
        plot_.function_points.reserve(count);
        plot_.derivative_points.reserve(count);
        auto coordinate = std::optional<scalar_t>{};
        try
        {
            for (auto index = first_index; index < last_index; ++index)
            {
                auto const x = step * (static_cast<scalar_t>(index) + scalar_t{0.5});
                if (!std::isfinite(x) || x <= scalar_t{0}) return invalid_range;
                coordinate = x;
                auto const y = curve(jet_t<scalar_t>{x, scalar_t{1}});

                // The legacy unchecked evaluator can still return nonfinite jets. This is a graph admission
                // check, not a diagnosis of the arithmetic that produced them. Revisit once jets are checked.
                if (!std::isfinite(primal(y)))
                {
                    return std::unexpected{failure_t{graph_sample_error_t::nonfinite_primal, x}};
                }
                if (!std::isfinite(tangent(y)))
                {
                    return std::unexpected{failure_t{graph_sample_error_t::nonfinite_tangent, x}};
                }
                plot_.function_points.push_back(point_t{x, primal(y)});
                plot_.derivative_points.push_back(point_t{x, tangent(y)});
            }
        }
        catch (shaping::curve_evaluation_exception_t<scalar_t> const& error)
        {
            return std::unexpected{failure_t{error.reason, coordinate}};
        }
        return {};
    }

    plot_t plot_;
    std::optional<status_t> status_;
};

} // namespace crv::ui
