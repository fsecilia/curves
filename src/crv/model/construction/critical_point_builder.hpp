// SPDX-License-Identifier: MIT

/// \file
/// \brief critical points of a finished curve, and the ones that can partition its integral
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/quadrature/integral.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace crv::model::construction {

enum class domain_end_error_reason_t : uint8_t
{
    not_finite,
    not_positive,
};

// describes a domain end that cannot bound a partition
template <std::floating_point scalar_t> struct domain_end_error_t
{
    domain_end_error_reason_t reason;
    scalar_t domain_end;

    constexpr auto operator==(domain_end_error_t const&) const noexcept -> bool = default;
};

// reports a rejected domain end to the builder's hosted callers
template <std::floating_point scalar_t>
using domain_end_exception_t = diagnostic_exception_t<domain_end_error_t<scalar_t>>;

// names the reason in untranslated diagnostics
constexpr auto error_name(domain_end_error_reason_t reason) -> std::string_view
{
    using enum domain_end_error_reason_t;
    switch (reason)
    {
        case not_finite: return "not_finite";
        case not_positive: return "not_positive";
    }
    std::unreachable();
}

// supplies what() for domain_end_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(domain_end_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("domain end {} rejected: {}", diagnostic.domain_end, error_name(diagnostic.reason));
}

// collects the critical points inside the domain and chooses which of them partition the integral
//
// The domain end must be finite and positive. It is checked before the curve is asked for points.
//
// Shaping can move distinct points so close together that the quadrature rule cannot place separate samples between
// them. Two points that coincide on paper can also land one rounding step apart. Adaptive quadrature rejects such an
// interval, so the integration partition leaves out any point that the rule cannot resolve from the previous admitted
// point, or from the domain end. Every interval of the result is therefore resolved, including the first and last.
//
// Leaving a point out says nothing about the feature there. The curve is unchanged, so quadrature still samples that
// feature and must converge on it or report that it could not. Consumers other than quadrature have no such limit, so
// they get every distinct point.
//
// The rule must be the one that integrates the partition.
template <std::floating_point t_scalar_t, typename t_rule_t>
    requires quadrature::classifies_geometry<t_rule_t, t_scalar_t>
struct critical_point_builder_t
{
    using scalar_t = t_scalar_t;
    using rule_t = t_rule_t;

    struct result_t
    {
        std::vector<scalar_t> all; // every distinct point strictly inside the domain, in order
        std::vector<scalar_t> integration; // those that the rule resolves
    };

    [[no_unique_address]] rule_t rule;

    template <typename curve_t> auto operator()(curve_t const& curve, scalar_t domain_end) const -> result_t
    {
        require_domain_end(domain_end);

        auto points = curve.critical_points();
        shaping::require_finite_critical_points(points, shaping::critical_point_origin_t::curve);
        std::erase_if(points, [&](auto value) { return !(scalar_t{0} < value && value < domain_end); });
        std::ranges::sort(points);
        auto const duplicates = std::ranges::unique(points);
        points.erase(duplicates.begin(), duplicates.end());

        auto integration = build_integration_partition(points, domain_end);
        return {.all = std::move(points), .integration = std::move(integration)};
    }

private:
    // admits sorted interior points that the rule resolves from their admitted neighbors
    auto build_integration_partition(std::vector<scalar_t> const& points, scalar_t domain_end) const
        -> std::vector<scalar_t>
    {
        auto result = std::vector<scalar_t>{};
        result.reserve(points.size());
        auto previous = scalar_t{0};
        for (auto const point : points)
        {
            // compare with the last admitted point, so a chain of close points cannot remove more than it has to
            if (!rule.resolves(previous, point) || !rule.resolves(point, domain_end)) continue;
            result.push_back(point);
            previous = point;
        }
        return result;
    }

    // throws unless the domain end can bound a partition
    static auto require_domain_end(scalar_t domain_end) -> void
    {
        using enum domain_end_error_reason_t;
        auto const reject = [domain_end] [[noreturn]] (domain_end_error_reason_t reason) {
            throw domain_end_exception_t<scalar_t>{
                domain_end_error_t<scalar_t>{.reason = reason, .domain_end = domain_end}};
        };

        if (!std::isfinite(domain_end)) reject(not_finite);
        if (domain_end <= scalar_t{0}) reject(not_positive);
    }
};

} // namespace crv::model::construction
