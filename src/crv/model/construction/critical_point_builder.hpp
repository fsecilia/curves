// SPDX-License-Identifier: MIT

/// \file
/// \brief critical points of a finished curve to integration and spline partitions
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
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
    not_representable, // rounded value is outside the fixed range
    rounds_to_zero,
};

// describes a domain end that cannot bound both the scalar and the fixed partition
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
        case not_representable: return "not_representable";
        case rounds_to_zero: return "rounds_to_zero";
    }
    std::unreachable();
}

// supplies what() for domain_end_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(domain_end_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("domain end {} rejected: {}", diagnostic.domain_end, error_name(diagnostic.reason));
}

// builds scalar integration and fixed spline partitions from finite critical points
//
// The domain end must be finite and positive and must round to a positive representable fixed value. It need not lie on
// the fixed grid: the scalar partition uses it as given and the fixed partition uses its nearest fixed value. It is
// checked before the curve is asked for points.
//
// Shaping can move distinct points so close together that the quadrature rule cannot place separate samples between
// them. Two points that coincide on paper can also land one rounding step apart. Adaptive quadrature rejects such an
// interval, so the integration partition leaves out any point that the rule cannot resolve from the previous admitted
// point, or from the domain end. Every interval of the result is therefore resolved, including the first and last.
//
// Leaving a point out says nothing about the feature there. The curve is unchanged, so quadrature still samples that
// feature and must converge on it or report that it could not. The spline partition is not restricted. It keeps every
// point that has its own fixed coordinate, because spline construction accepts intervals one quantum wide.
//
// The rule must be the one that integrates the partition.
template <std::floating_point t_scalar_t, is_fixed t_x_t, typename t_rule_t>
    requires quadrature::classifies_geometry<t_rule_t, t_scalar_t>
struct critical_point_builder_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;
    using rule_t = t_rule_t;

    struct result_t
    {
        std::vector<scalar_t> integration;
        std::vector<x_t> spline;
    };

    [[no_unique_address]] rule_t rule;

    template <typename curve_t> auto operator()(curve_t const& curve, scalar_t domain_end) const -> result_t
    {
        auto const fixed_domain_end = admit_domain_end(domain_end);

        auto points = curve.critical_points();
        shaping::require_finite_critical_points(points, shaping::critical_point_origin_t::curve);
        std::erase_if(points, [&](auto value) { return !(scalar_t{0} < value && value < domain_end); });
        std::ranges::sort(points);

        return {
            .integration = build_integration_partition(points, domain_end),
            .spline = build_spline_partition(points, fixed_domain_end),
        };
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

    // rounds sorted interior points to distinct fixed coordinates inside the fixed domain
    static auto build_spline_partition(std::vector<scalar_t> const& points, x_t fixed_domain_end) -> std::vector<x_t>
    {
        auto result = std::vector<x_t>{};
        result.reserve(points.size());
        for (auto const point : points)
        {
            // rounding is monotonic, so a point inside the admitted domain is representable too
            auto const fixed_point = to_fixed<x_t>(point);
            if (x_t{} < fixed_point && fixed_point < fixed_domain_end) result.push_back(fixed_point);
        }
        auto const duplicates = std::ranges::unique(result);
        result.erase(duplicates.begin(), duplicates.end());
        return result;
    }

    // converts a valid domain end or throws before any unsafe conversion
    static auto admit_domain_end(scalar_t domain_end) -> x_t
    {
        using enum domain_end_error_reason_t;
        auto const reject = [domain_end] [[noreturn]] (domain_end_error_reason_t reason) {
            throw domain_end_exception_t<scalar_t>{
                domain_end_error_t<scalar_t>{.reason = reason, .domain_end = domain_end}};
        };

        if (!std::isfinite(domain_end)) reject(not_finite);
        if (domain_end <= scalar_t{0}) reject(not_positive);
        if (!fixed_converter_t<x_t>{}.is_representable(domain_end)) reject(not_representable);

        auto const result = to_fixed<x_t>(domain_end);
        if (result == x_t{}) reject(rounds_to_zero);
        return result;
    }
};

} // namespace crv::model::construction
