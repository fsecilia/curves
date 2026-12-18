// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <cassert>
#include <cstddef>
#include <expected>
#include <vector>

namespace crv::spline {

/// seeds one initial interval directly between each pair of supplied knots
///
/// Supplied knot positions are exact fixed-point geometry. They are not aligned to min_width, and one fixed quantum is
/// a valid interval width. The whole partition is admitted before the target is sampled, so a rejected partition leaves
/// the pool empty.
///
/// Each interval is inserted exactly as interval_factory_t returns it. That factory admits every residual field before
/// returning an accepted interval, so the pool's ordering never sees an invalid weighted error and this seeder does not
/// check the fields again. An exception from interval construction stops seeding; earlier intervals stay in the
/// workspace, which the generator clears on entry.
template <typename typestate_t, typename subdomain_factory_t, typename interval_factory_t, int_t max_segment_count,
    int_t log2_domain_end>
struct refinement_pool_seeder_t
{
    using x_t = subdomain_factory_t::x_t;
    using scalar_t = subdomain_factory_t::scalar_t;
    using jet_t = subdomain_factory_t::jet_t;
    using function_sample_t = subdomain_factory_t::function_sample_t;
    using error_t = interval_factory_t::error_t;
    using next_t = typestate_t::next_t;
    using result_t = std::expected<next_t, error_t>;

    using critical_points_t = std::vector<x_t>;

    [[no_unique_address]] subdomain_factory_t create_subdomain;
    [[no_unique_address]] interval_factory_t create_interval;

    static constexpr auto domain_end = x_t{1} << log2_domain_end;

    static_assert(max_segment_count > 0);
    static_assert(x_t{0} < domain_end);

    constexpr auto operator()(typestate_t&& state, auto const& target, critical_points_t const& critical_points) const
        -> result_t
    {
        auto& workspace = state.workspace;
        auto& refinement_pool = workspace.refinement_pool;
        assert(refinement_pool.empty());

        if (auto const admitted = admit_partition(critical_points); !admitted)
        {
            return std::unexpected{admitted.error()};
        }

        auto left_x = x_t{0};
        auto left_sample = sample_transfer(target, jet_t{from_fixed<scalar_t>(left_x), scalar_t{1}});

        for (auto const right_x : critical_points)
        {
            auto seeded = seed_interval(target, left_sample, left_x, right_x, refinement_pool);
            if (!seeded) return std::unexpected{seeded.error()};
            left_sample = *seeded;
            left_x = right_x;
        }

        auto seeded = seed_interval(target, left_sample, left_x, domain_end, refinement_pool);
        if (!seeded) return std::unexpected{seeded.error()};

        return next_t{workspace};
    }

private:
    /// requires strictly increasing knots in (0, domain_end) whose intervals fit the segment budget
    ///
    /// Geometry is checked first because a segment count only means something for a valid partition.
    static constexpr auto admit_partition(critical_points_t const& critical_points) -> std::expected<void, error_t>
    {
        using enum spline_construction_error_reason_t;

        auto left = x_t{0};
        for (auto const right : critical_points)
        {
            if (!(left < right && right < domain_end))
            {
                return std::unexpected{error_t{.reason = invalid_seed_partition, .left = left, .right = right}};
            }
            left = right;
        }

        // n knots form n + 1 intervals
        if (critical_points.size() >= static_cast<std::size_t>(max_segment_count))
        {
            return std::unexpected{error_t{.reason = segment_budget_exhausted, .left = x_t{0}, .right = domain_end}};
        }

        return {};
    }

    constexpr auto seed_interval(auto const& target, function_sample_t const& left_sample, x_t left_x, x_t right_x,
        auto& refinement_pool) const -> std::expected<function_sample_t, error_t>
    {
        auto const subdomain = create_subdomain(target, left_sample, left_x, right_x);
        auto interval = create_interval(target, subdomain);
        if (!interval) return std::unexpected{interval.error()};
        refinement_pool.emplace(*interval);
        return subdomain.right;
    }
};

} // namespace crv::spline
