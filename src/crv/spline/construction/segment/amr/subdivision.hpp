// SPDX-License-Identifier: MIT

/// \file
/// \brief amr geometry, subdivision, and convergence
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <expected>

namespace crv::spline {

/// result of subdividing an interval
template <typename t_interval_t> struct subdivision_t
{
    using interval_t = t_interval_t;

    interval_t left;
    interval_t right;
};

/// subdivides an interval
///
/// Both children come from interval_factory_t, so each published child has an admitted residual. The left child is
/// built first; a failure or exception from either child returns nothing, so the caller replaces the parent only with a
/// complete pair.
template <typename t_subdivision_t, typename bisector_t, typename interval_factory_t> struct subdivider_t
{
    using subdivision_t = t_subdivision_t;

    using interval_t = interval_factory_t::interval_t;
    using scalar_t = interval_t::scalar_t;
    using error_t = interval_factory_t::error_t;
    using result_t = std::expected<subdivision_t, error_t>;

    [[no_unique_address]] bisector_t bisect;
    interval_factory_t create_interval;

    constexpr auto operator()(auto const& target, interval_t const& interval) const -> result_t
    {
        auto const child_domains = bisect(target, interval.subdomain);

        auto left = create_interval(target, child_domains.left);
        if (!left) return std::unexpected{left.error()};

        auto right = create_interval(target, child_domains.right);
        if (!right) return std::unexpected{right.error()};

        return subdivision_t{.left = *left, .right = *right};
    }
};

} // namespace crv::spline
