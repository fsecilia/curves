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
/// Every consumer that needs a production spline is given one of these. The same target therefore always gives the
/// same spline and the same report, whether it was built a moment ago or kept from earlier.
///
/// The target is only borrowed. It is evaluated through its concrete type, and neither it nor its quadrature cache is
/// copied, so it can be fitted again.
///
/// The spline factory reports a target that has no runtime spline in its result. A target that cannot be evaluated, or
/// whose segments cannot be represented, is reported by throwing. These exceptions propagate unchanged.
template <typename t_spline_policy_t, typename t_spline_factory_t> struct gain_fitter_t
{
    using spline_policy_t = t_spline_policy_t;
    using spline_factory_t = t_spline_factory_t;

    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = spline_policy_t::spline_t;
    using quality_report_t = gain_quality_report_t<typename spline_policy_t::refinement_report_t>;
    using error_t = spline::spline_construction_error_t<x_t>;
    using result_t = std::expected<quality_report_t, error_t>;

    // This domain end can bound a partition and has an exact fixed value, so the spline partition cannot reject it. Its
    // domain end error is not a failure that callers have to report.
    static_assert(0 < spline_policy_t::domain_end
        && spline_policy_t::domain_end <= (std::numeric_limits<typename x_t::value_t>::max() >> x_t::frac_bits));

    // The spline tolerance is a policy constant, so spline_tolerance_error_t is not one either. Admission throws for an
    // invalid constant, which fails constant evaluation here.
    static_assert(spline::admit_spline_tolerance(scalar_t{spline_policy_t::spline_gain_tolerance}) >= scalar_t{0});

    [[no_unique_address]] spline_factory_t build_spline;

    /// \param interpreted interpreted_target_t, or a type with the same members
    /// \pre the target was built over the domain of the policy
    template <typename interpreted_target_t>
    [[nodiscard]] auto operator()(gain_t& gain, interpreted_target_t const& interpreted) const -> result_t
    {
        assert(interpreted.domain_end == domain_end && "gain_fitter_t: target must cover the domain of the spline");

        auto spline_result = build_spline(gain, interpreted.target, spline_policy_t::spline_gain_tolerance,
            spline::create_spline_partition<x_t>(interpreted.critical_points, domain_end));
        if (!spline_result) return std::unexpected{spline_result.error()};

        return quality_report_t{
            .spline = *std::move(spline_result),
            .integration_error
            = interpreted.integration.and_then([](auto const& report) { return report.limited_gain_error; }),
        };
    }

private:
    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
};

} // namespace crv::pipeline::configuration::construction
