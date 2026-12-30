// SPDX-License-Identifier: MIT

/// \file
/// \brief adaptive quadrature segment-stack seeding
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/construction/assessable_interval.hpp>
#include <crv/quadrature/construction/sampled_integral.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <crv/quadrature/partition.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <ranges>
#include <utility>

namespace crv::quadrature::construction {

/// seeds empty stack with domain-level segments
template <std::floating_point t_scalar_t> class stack_seeder_t
{
public:
    using scalar_t = t_scalar_t;

    /// seeds one stack segment between each critical point
    ///
    /// 0 and domain_end are implied. With no critical points, one segment covers the full domain.
    ///
    /// The whole partition is checked before the integral is evaluated or the stack is changed. It must already be
    /// normalized: after conversion to scalar_t, critical points must be finite, strictly increasing, and inside
    /// (0, domain_end). Any positive width is valid, including segments between adjacent representable scalars.
    ///
    /// Each segment's share of the tolerance follows its share of the width. That fraction is at most one, so the share
    /// is always finite, but it may round to zero.
    ///
    /// Immediately before its coarse integral, each segment must be assessable, as the bisector also requires of every
    /// parent: see require_assessable(). A valid partition can still contain a segment that adaptive refinement cannot
    /// assess, such as one between adjacent scalars. Its coarse area could never serve as a baseline, so it is rejected
    /// before its integrand is sampled. Segments are seeded from right to left, so with several such segments the
    /// rightmost is reported.
    ///
    /// A failure while assessing or integrating leaves the segments seeded so far on the stack.
    ///
    /// \pre stack.empty()
    /// \pre global_tolerance is finite and positive
    /// \throws partition_exception_t<scalar_t> if the partition is invalid
    /// \throws adaptive_exception_t<scalar_t> if a segment cannot be assessed, or the integral returns an area that is
    /// not finite
    template <is_construction_integral<scalar_t> integral_t>
    auto seed(auto& stack, integral_t const& integral, scalar_t domain_end, scalar_t global_tolerance,
        critical_point_range<scalar_t> auto const& critical_points) const -> void
    {
        using segment_t = segment_for_t<integral_t, scalar_t>;
        assert(stack.empty() && "stack_seeder_t: stack must be empty before seeding");
        admit_partition(domain_end, critical_points);

        // push in reverse order so leftmost segment pops first
        auto right = domain_end;
        for (auto const critical_point : critical_points | std::views::reverse)
        {
            auto const left = static_cast<scalar_t>(critical_point);
            auto coarse = coarse_integral(integral, left, right);
            stack.push_back(segment_t{
                .left = left,
                .right = right,
                .coarse_integral = coarse.sum,
                .tolerance = global_tolerance * ((right - left) / domain_end),
                .depth = 0,
                .samples = std::move(coarse.samples),
            });

            right = left;
        }

        auto coarse = coarse_integral(integral, scalar_t{0}, right);
        stack.push_back(segment_t{
            .left = scalar_t{0},
            .right = right,
            .coarse_integral = coarse.sum,
            .tolerance = global_tolerance * (right / domain_end),
            .depth = 0,
            .samples = std::move(coarse.samples),
        });
    }

private:
    // integrates an assessable segment
    template <is_construction_integral<scalar_t> integral_t>
    static auto coarse_integral(integral_t const& integral, scalar_t left, scalar_t right)
        -> primary_area_for_t<integral_t, scalar_t>
    {
        require_assessable(integral, left, right);

        auto area = primary_integral(integral, left, right);
        if (!std::isfinite(area.sum))
        {
            throw adaptive_exception_t<scalar_t>{adaptive_error_t<scalar_t>{
                .reason = adaptive_error_reason_t::coarse_area_not_finite, .left = left, .right = right}};
        }
        return area;
    }

    static auto admit_partition(scalar_t domain_end, critical_point_range<scalar_t> auto const& critical_points) -> void
    {
        using enum partition_error_reason_t;

        require_domain_end(domain_end);

        auto index = std::size_t{};
        auto previous = scalar_t{0};
        for (auto const& critical_point : critical_points)
        {
            auto const current = static_cast<scalar_t>(critical_point);
            if (!std::isfinite(current)) reject(critical_point_not_finite, index, current);
            if (current <= scalar_t{0} || domain_end <= current) reject(critical_point_outside_domain, index, current);
            if (current <= previous) reject(critical_points_not_increasing, index, current);

            previous = current;
            ++index;
        }
    }

    [[noreturn]] static auto reject(partition_error_reason_t reason, std::size_t index, scalar_t coordinate) -> void
    {
        throw partition_exception_t<scalar_t>{
            partition_error_t<scalar_t>{.reason = reason, .index = index, .coordinate = coordinate}};
    }
};

} // namespace crv::quadrature::construction
