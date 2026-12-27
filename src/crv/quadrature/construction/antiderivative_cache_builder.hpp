// SPDX-License-Identifier: MIT

/// \file
/// \brief constructs cached antiderivative prefixes from accepted quadrature segments
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <cmath>
#include <concepts>
#include <optional>
#include <utility>
#include <vector>

namespace crv::quadrature::construction {
namespace detail {

// finds std::isfinite for scalar accumulators; other accumulators provide their own through ADL
using std::isfinite;

// rejects classification of an accumulator through an implicit conversion to a scalar
//
// Without this, std::isfinite(double) would accept any accumulator that converts to its total, and would test only
// that total. A failure hidden in the rest of its state would pass. An accumulator's own isfinite() is an exact match
// and not a template, so it is preferred to this one. This is the same "poison pill" the standard ranges customization
// points use.
template <typename value_t>
    requires(!std::floating_point<value_t>)
auto isfinite(value_t const&) -> bool = delete;

/// tests whether the whole state of an accumulator is still usable
template <typename accumulator_t> constexpr auto is_finite_state(accumulator_t const& accumulator) noexcept -> bool
{
    return isfinite(accumulator);
}

/// requires the operations the cache builder uses to keep a running total
///
/// isfinite() classifies the whole state of the accumulator, not just the total it converts to. It must report false
/// whenever a later addition could no longer be trusted, even if the converted total is still finite. A plain
/// floating-point scalar satisfies this through std::isfinite. Any other accumulator must provide its own isfinite()
/// for argument-dependent lookup; an implicit conversion to the scalar is not enough.
template <typename accumulator_t, typename scalar_t>
concept cache_accumulator = std::default_initializable<accumulator_t>
    && requires(accumulator_t& accumulator, accumulator_t const& state, scalar_t value) {
           accumulator += value;
           { static_cast<scalar_t>(state) } -> std::same_as<scalar_t>;
           { isfinite(state) } -> std::same_as<bool>;
       };

} // namespace detail

/// accumulates accepted quadrature segments into an antiderivative cache
///
/// This owns admission of cache data. The cache trusts its arrays, so every boundary, area, error, and running total is
/// checked here before it is retained. Each segment is checked before it is combined with the others. Combining first
/// could hide a bad value: max() discards a NaN in its second argument.
///
/// After each addition, both the accumulator's state and the total it converts to are checked. A finite total does not
/// show that the state is usable. The compensation of compensated_accumulator_t can overflow while its sum is still
/// finite. That happens when an area near the largest finite scalar is added to a total of the opposite sign. The next
/// addition would be lost, so the builder rejects that state through the accumulator's isfinite(). The converted total
/// is checked as well, because it is what the cache publishes. That way the builder does not depend on how an
/// accumulator's conversion relates to its classification.
///
/// A builder is used once. After append() throws, discard it: its totals may already include the rejected segment.
template <std::floating_point t_scalar_t, detail::cache_accumulator<t_scalar_t> t_accumulator_t>
class antiderivative_cache_builder_t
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
        std::optional<mean_error_t<scalar_t>> limited_mean_error{}; // see adaptive_integration_receipt_t

        constexpr auto operator==(result_t const&) const noexcept -> bool = default;
    };

    /// \param first_query smallest positive coordinate at which a mean will be used, or 0 if that is not known
    explicit constexpr antiderivative_cache_builder_t(scalar_t first_query = 0) : first_query_{first_query}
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
    /// area is not finite, the error is not finite and nonnegative, or a running total or its accumulator state is no
    /// longer finite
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
        require(is_usable(running_area_, cumulative_sum), area_total_not_finite, right_bound);

        running_error_ += error;
        require(is_usable(running_error_, static_cast<scalar_t>(running_error_)), error_total_not_finite, right_bound);

        max_error_ = max(max_error_, error);
        if (refinement_limited) record_limited_error(right_bound, error);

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
            .refinement_limited = limited_mean_error_.has_value(),
            .limited_mean_error = limited_mean_error_,
        };
    }

private:
    // adds a limited interval's error to every mean that includes it
    //
    // Between limited intervals, the same total is divided by an increasing coordinate. The error of the mean is
    // therefore largest where such an interval has just ended, or at the first query if that is later.
    constexpr auto record_limited_error(scalar_t right_bound, scalar_t error) -> void
    {
        running_limited_error_ += error;

        auto const coordinate = max(right_bound, first_query_);
        auto const mean_error = static_cast<scalar_t>(running_limited_error_) / coordinate;
        if (!limited_mean_error_ || mean_error > limited_mean_error_->error)
        {
            limited_mean_error_ = {.error = mean_error, .coordinate = coordinate};
        }
    }

    // tests both the state of a running total and the value it publishes
    static constexpr auto is_usable(accumulator_t const& accumulator, scalar_t total) noexcept -> bool
    {
        return detail::is_finite_state(accumulator) && std::isfinite(total);
    }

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

    scalar_t first_query_;
    accumulator_t running_limited_error_{};
    std::optional<mean_error_t<scalar_t>> limited_mean_error_{};
};

/// creates fresh one-shot antiderivative cache builders
template <std::floating_point t_scalar_t, detail::cache_accumulator<t_scalar_t> t_accumulator_t>
struct antiderivative_cache_builder_factory_t
{
    using scalar_t = t_scalar_t;
    using builder_t = antiderivative_cache_builder_t<scalar_t, t_accumulator_t>;

    constexpr auto operator()(scalar_t first_query) const -> builder_t { return builder_t{first_query}; }
};

} // namespace crv::quadrature::construction
