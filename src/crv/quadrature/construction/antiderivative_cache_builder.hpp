// SPDX-License-Identifier: MIT

/// \file
/// \brief constructs cached antiderivative prefixes from accepted quadrature segments
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <cmath>
#include <concepts>
#include <utility>
#include <vector>

namespace crv::quadrature::construction {

/// accumulates accepted quadrature segments into an antiderivative cache
///
/// This owns admission of cache data. The cache trusts its arrays, so every boundary, area, error, and running total is
/// checked here before it is retained. Each segment is checked before it is combined with the others. Combining first
/// could hide a bad value: max() discards a NaN in its second argument.
///
/// The accumulator must convert to a nonfinite scalar whenever its state is no longer usable, because only the
/// conversion is checked. compensated_accumulator_t does: its sum and compensation are added, and a nonfinite one
/// always survives that. The compensation can overflow while the sum is still finite, but only when an area near the
/// largest finite scalar is added to a total of the opposite sign. That is rejected too, because the next addition
/// would be lost.
///
/// A builder is used once. After append() throws, discard it: its totals may already include the rejected segment.
template <std::floating_point t_scalar_t, typename t_accumulator_t> class antiderivative_cache_builder_t
{
public:
    using scalar_t = t_scalar_t;
    using accumulator_t = t_accumulator_t;
    using cache_t = quadrature::antiderivative_cache_t<scalar_t>;

    struct result_t
    {
        cache_t cache;
        scalar_t achieved_error;
        scalar_t max_error;
        bool refinement_limited = false;

        constexpr auto operator==(result_t const&) const noexcept -> bool = default;
    };

    constexpr antiderivative_cache_builder_t()
    {
        boundaries_.reserve(32);
        boundaries_.push_back(scalar_t{0});

        cumulative_sums_.reserve(32);
        cumulative_sums_.push_back(scalar_t{0});
    }

    /// adds the segment from the last retained boundary to right_bound
    ///
    /// Areas and prefixes may be negative or zero. Reaching a refinement limit is not an error; it is only recorded.
    ///
    /// \throws antiderivative_cache_exception_t<scalar_t> if the boundary is not finite and above the previous one, the
    /// area is not finite, the error is not finite and nonnegative, or a running total overflows
    constexpr auto append(scalar_t right_bound, scalar_t area, scalar_t error, bool refinement_limited = false) -> void
    {
        using enum antiderivative_cache_error_reason_t;

        // the last boundary is finite, so infinity would pass the ordering check alone
        require(std::isfinite(right_bound), boundary_not_finite, right_bound);
        require(right_bound > boundaries_.back(), boundary_not_increasing, right_bound);
        require(std::isfinite(area), area_not_finite, right_bound);
        require(std::isfinite(error), error_not_finite, right_bound);
        require(error >= scalar_t{0}, error_negative, right_bound);

        running_area_ += area;
        auto const cumulative_sum = static_cast<scalar_t>(running_area_);
        require(std::isfinite(cumulative_sum), area_total_not_finite, right_bound);

        running_error_ += error;
        require(std::isfinite(static_cast<scalar_t>(running_error_)), error_total_not_finite, right_bound);

        max_error_ = max(max_error_, error);
        refinement_limited_ |= refinement_limited;

        boundaries_.push_back(right_bound);
        cumulative_sums_.push_back(cumulative_sum);
    }

    /// publishes the cache and its error metrics
    ///
    /// This cannot fail, because append() already checked everything published here.
    constexpr auto finalize() && noexcept -> result_t
    {
        return {
            .cache = cache_t{std::move(boundaries_), std::move(cumulative_sums_)},
            .achieved_error = static_cast<scalar_t>(running_error_),
            .max_error = max_error_,
            .refinement_limited = refinement_limited_,
        };
    }

private:
    constexpr auto require(bool valid, antiderivative_cache_error_reason_t reason, scalar_t right_bound) const -> void
    {
        if (valid) return;
        throw antiderivative_cache_exception_t<scalar_t>{
            antiderivative_cache_error_t<scalar_t>{.reason = reason, .left = boundaries_.back(), .right = right_bound}};
    }

    std::vector<scalar_t> boundaries_;
    std::vector<scalar_t> cumulative_sums_;
    accumulator_t running_area_{};
    accumulator_t running_error_{};
    scalar_t max_error_{};
    bool refinement_limited_{};
};

/// creates fresh one-shot antiderivative cache builders
template <std::floating_point t_scalar_t, typename t_accumulator_t> struct antiderivative_cache_builder_factory_t
{
    using builder_t = antiderivative_cache_builder_t<t_scalar_t, t_accumulator_t>;

    constexpr auto operator()() const -> builder_t { return {}; }
};

} // namespace crv::quadrature::construction
