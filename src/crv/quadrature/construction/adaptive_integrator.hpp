// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/adaptive_argument_error.hpp>
#include <crv/quadrature/adaptive_integration_receipt.hpp>
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <crv/quadrature/partition.hpp>
#include <cmath>
#include <concepts>
#include <utility>
#include <vector>

namespace crv::quadrature::construction {

/// adaptive quadrature construction engine
template <std::floating_point t_scalar_t, typename t_cache_builder_factory_t, typename t_subdivider_t,
    typename t_stack_seeder_t>
class adaptive_integrator_t
{
public:
    using scalar_t = t_scalar_t;
    using cache_builder_factory_t = t_cache_builder_factory_t;
    using subdivider_t = t_subdivider_t;
    using stack_seeder_t = t_stack_seeder_t;

    using receipt_t = quadrature::adaptive_integration_receipt_t<scalar_t>;

    struct result_t
    {
        using cache_t = quadrature::antiderivative_cache_t<scalar_t>;
        using receipt_t = quadrature::adaptive_integration_receipt_t<scalar_t>;

        cache_t cache;
        receipt_t receipt;
    };

    constexpr adaptive_integrator_t(
        cache_builder_factory_t cache_builder_factory, subdivider_t subdivider, stack_seeder_t stack_seeder)
        : cache_builder_factory_{std::move(cache_builder_factory)}, subdivider_{std::move(subdivider)},
          stack_seeder_{std::move(stack_seeder)}
    {
        stack_.reserve(32);
    }

    /// constructs an antiderivative cache and adaptive integration receipt
    ///
    /// The tolerance must be finite and positive, and the depth limit nonnegative. At a depth limit of zero, each seed
    /// is still assessed once but never split. Both are checked before any dependency is used. The stack seeder then
    /// rejects an invalid partition by throwing. The monotone refinement policy also requires a finite, positive
    /// mean tolerance and an origin allowance. If that has a first query, it must be finite and inside
    /// (0, domain_end). The integrator remains usable after any failure.
    ///
    /// The cache builder checks every segment and running total as it is accepted, so nothing is left to check when the
    /// cache and receipt are published. A failure before then publishes neither.
    ///
    /// \pre for the monotone construction path, the integrand is monotone on each supplied partition interval
    /// between its one-sided endpoints
    /// \throws adaptive_argument_exception_t<scalar_t> if either tolerance, the depth limit, or the first query is
    /// invalid
    template <typename integral_t, typename... refinement_args_t>
    constexpr auto operator()(integral_t const& integral, scalar_t domain_end, scalar_t tolerance, int_t depth_limit,
        critical_point_range<scalar_t> auto const& critical_points, refinement_args_t const&... refinement_args) const
        -> result_t
    {
        // retain stack capacity and discard any segments left by an interrupted construction
        stack_.clear();
        admit_arguments(domain_end, tolerance, depth_limit, refinement_args...);

        auto cache_builder = cache_builder_factory_(first_query(refinement_args...));

        stack_seeder_.seed(stack_, integral, domain_end, tolerance, critical_points);
        subdivider_.run(stack_, integral, cache_builder, depth_limit, refinement_args...);

        auto cache_result = std::move(cache_builder).finalize();
        auto const receipt = receipt_t{
            .requested_tolerance = tolerance,
            .achieved_error = cache_result.achieved_error,
            .max_error = cache_result.max_error,
            .segment_count = cache_result.cache.segment_count(),
            .refinement_limited = cache_result.refinement_limited,
            .limited_mean_error = cache_result.limited_mean_error,
        };

        return {.cache = std::move(cache_result.cache), .receipt = receipt};
    }

private:
    using segment_t = subdivider_t::segment_t;
    using stack_t = std::vector<segment_t>;

    // means can be used anywhere unless the origin allowance says otherwise
    static constexpr auto first_query() noexcept -> scalar_t { return 0; }
    static constexpr auto first_query(scalar_t, origin_allowance_t<scalar_t> const& origin_allowance) noexcept
        -> scalar_t
    {
        return origin_allowance.first_query.value_or(scalar_t{0});
    }

    // validates the common limits without inspecting any audit parameters
    static constexpr auto admit_common_arguments(scalar_t tolerance, int_t depth_limit, auto const& reject) -> void
    {
        using enum adaptive_argument_error_reason_t;
        if (!std::isfinite(tolerance)) reject(tolerance_not_finite);
        if (tolerance <= scalar_t{0}) reject(tolerance_not_positive);
        if (depth_limit < int_t{0}) reject(depth_limit_negative);
    }

    static constexpr auto admit_arguments(scalar_t, scalar_t tolerance, int_t depth_limit) -> void
    {
        admit_common_arguments(tolerance, depth_limit, [=] [[noreturn]] (adaptive_argument_error_reason_t reason) {
            throw adaptive_argument_exception_t<scalar_t>{adaptive_argument_error_t<scalar_t>{
                .reason = reason, .tolerance = tolerance, .depth_limit = depth_limit}};
        });
    }

    static constexpr auto admit_arguments(scalar_t domain_end, scalar_t tolerance, int_t depth_limit,
        scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) -> void
    {
        using enum adaptive_argument_error_reason_t;
        auto const reject = [=] [[noreturn]] (adaptive_argument_error_reason_t reason) {
            throw adaptive_argument_exception_t<scalar_t>{adaptive_argument_error_t<scalar_t>{.reason = reason,
                .tolerance = tolerance,
                .depth_limit = depth_limit,
                .mean_tolerance = mean_tolerance,
                .first_query = origin_allowance.first_query}};
        };
        admit_common_arguments(tolerance, depth_limit, reject);
        if (!std::isfinite(mean_tolerance)) reject(mean_tolerance_not_finite);
        if (mean_tolerance <= scalar_t{0}) reject(mean_tolerance_not_positive);

        if (!origin_allowance.first_query) return;
        auto const first_query = *origin_allowance.first_query;
        if (!std::isfinite(first_query)) reject(first_query_not_finite);
        if (first_query <= scalar_t{0}) reject(first_query_not_positive);

        // leave an invalid domain end to partition admission, which reports it as such
        if (scalar_t{0} < domain_end && domain_end <= first_query) reject(first_query_outside_domain);
    }

    [[no_unique_address]] cache_builder_factory_t cache_builder_factory_;
    [[no_unique_address]] subdivider_t subdivider_;
    [[no_unique_address]] stack_seeder_t stack_seeder_;
    mutable stack_t stack_;
};

} // namespace crv::quadrature::construction
