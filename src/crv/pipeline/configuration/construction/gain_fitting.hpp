// SPDX-License-Identifier: MIT

/// \file
/// \brief interpreted mathematical target to production gain spline
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/pipeline/configuration/construction/gain_quality_report.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/spline_partition.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <cassert>
#include <expected>
#include <limits>
#include <utility>

namespace crv::pipeline::configuration::construction {

/// fits a gain spline to a finished target, with a report of how well it fits
///
/// Every consumer that fits a production spline does so here. The same target therefore always gives the same spline
/// and the same report, whether it was built a moment ago or kept from earlier.
///
/// The target is only borrowed. It is evaluated through its concrete type, and neither it nor its quadrature cache is
/// copied, so it can be fitted again.
///
/// The spline factory reports a target that has no runtime spline in its result. A target that cannot be evaluated, or
/// whose segments cannot be represented, is reported by throwing. These exceptions propagate unchanged.
///
/// \param build_spline production spline factory, or a substitute for it
/// \param interpreted interpreted_target_t, or a type with the same members
/// \pre the target was built over the domain of the policy
template <typename spline_policy_t, typename spline_factory_t, typename interpreted_target_t>
auto fit_gain(spline_factory_t const& build_spline, typename spline_policy_t::spline_t& gain,
    interpreted_target_t const& interpreted)
    -> std::expected<gain_quality_report_t<typename spline_policy_t::refinement_report_t>,
        spline::spline_construction_error_t<typename spline_policy_t::x_t>>
{
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using quality_report_t = gain_quality_report_t<typename spline_policy_t::refinement_report_t>;

    // This domain end can bound a partition and has an exact fixed value, so the spline partition cannot reject it. Its
    // domain end error is not a failure that callers have to report.
    static_assert(0 < spline_policy_t::domain_end
        && spline_policy_t::domain_end <= (std::numeric_limits<typename x_t::value_t>::max() >> x_t::frac_bits));

    // The spline tolerance is a policy constant, so spline_tolerance_error_t is not one either. Admission throws for an
    // invalid constant, which fails constant evaluation here.
    static_assert(spline::admit_spline_tolerance(scalar_t{spline_policy_t::spline_gain_tolerance}) >= scalar_t{0});

    // the target is built over the same domain that the spline covers
    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    assert(interpreted.domain_end == domain_end && "fit_gain: target must cover the domain of the spline");

    auto spline_result = build_spline(gain, interpreted.target, spline_policy_t::spline_gain_tolerance,
        spline::create_spline_partition<x_t>(interpreted.critical_points, domain_end));
    if (!spline_result) return std::unexpected{spline_result.error()};

    return quality_report_t{
        .spline = *std::move(spline_result),
        .integration_error
        = interpreted.integration.and_then([](auto const& report) { return report.limited_gain_error; }),
    };
}

} // namespace crv::pipeline::configuration::construction
