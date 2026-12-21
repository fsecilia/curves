// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/adaptive_argument_error.hpp>
#include <crv/quadrature/adaptive_integration_receipt.hpp>
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <crv/quadrature/partition.hpp>
#include <cmath>
#include <concepts>
#include <optional>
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
    /// rejects an invalid partition by throwing. If present, mean_tolerance enables the residual audit and must also
    /// be finite and positive. The integrator remains usable after any failure.
    ///
    /// The cache builder checks every segment and running total as it is accepted, so nothing is left to check when the
    /// cache and receipt are published. A failure before then publishes neither.
    ///
    /// \pre if mean_tolerance is present, the integrand is monotone on each supplied partition interval between
    /// its one-sided endpoints
    /// \throws adaptive_argument_exception_t<scalar_t> if either tolerance or the depth limit is invalid
    template <typename integral_t>
    constexpr auto operator()(integral_t const& integral, scalar_t domain_end, scalar_t tolerance, int_t depth_limit,
        critical_point_range<scalar_t> auto const& critical_points,
        std::optional<scalar_t> mean_tolerance = std::nullopt) const -> result_t
    {
        // retain stack capacity and discard any segments left by an interrupted construction
        stack_.clear();
        admit_arguments(tolerance, depth_limit, mean_tolerance);

        auto cache_builder = cache_builder_factory_();

        stack_seeder_.seed(stack_, integral, domain_end, tolerance, critical_points);
        subdivider_.run(stack_, integral, cache_builder, depth_limit, mean_tolerance);

        auto cache_result = std::move(cache_builder).finalize();
        auto const receipt = receipt_t{
            .requested_tolerance = tolerance,
            .achieved_error = cache_result.achieved_error,
            .max_error = cache_result.max_error,
            .segment_count = cache_result.cache.segment_count(),
            .refinement_limited = cache_result.refinement_limited,
        };

        return {.cache = std::move(cache_result.cache), .receipt = receipt};
    }

private:
    using segment_t = construction::segment_t<scalar_t>;
    using stack_t = std::vector<segment_t>;

    static constexpr auto admit_arguments(scalar_t tolerance, int_t depth_limit, std::optional<scalar_t> mean_tolerance)
        -> void
    {
        using enum adaptive_argument_error_reason_t;
        auto const reject = [=](adaptive_argument_error_reason_t reason) {
            throw adaptive_argument_exception_t<scalar_t>{adaptive_argument_error_t<scalar_t>{.reason = reason,
                .tolerance = tolerance,
                .depth_limit = depth_limit,
                .mean_tolerance = mean_tolerance}};
        };

        if (!std::isfinite(tolerance)) reject(tolerance_not_finite);
        if (tolerance <= scalar_t{0}) reject(tolerance_not_positive);
        if (depth_limit < int_t{0}) reject(depth_limit_negative);
        if (mean_tolerance)
        {
            if (!std::isfinite(*mean_tolerance)) reject(mean_tolerance_not_finite);
            if (*mean_tolerance <= scalar_t{0}) reject(mean_tolerance_not_positive);
        }
    }

    [[no_unique_address]] cache_builder_factory_t cache_builder_factory_;
    [[no_unique_address]] subdivider_t subdivider_;
    [[no_unique_address]] stack_seeder_t stack_seeder_;
    mutable stack_t stack_;
};

} // namespace crv::quadrature::construction
