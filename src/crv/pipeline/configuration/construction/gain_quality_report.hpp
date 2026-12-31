// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <concepts>
#include <optional>

namespace crv::pipeline::configuration::construction {

/// returns an integration error if it exceeds the tolerance of a published gain
///
/// Integration aims for much less error than this, so it can stop early without any effect worth reporting.
template <std::floating_point scalar_t>
constexpr auto find_excessive_integration_error(std::optional<quadrature::mean_error_t<scalar_t>> const& error,
    scalar_t gain_tolerance) noexcept -> std::optional<quadrature::mean_error_t<scalar_t>>
{
    if (!error || error->error <= gain_tolerance) return std::nullopt;
    return error;
}

/// describes how closely a compiled gain follows its authored curve
///
/// There are two independent sources of error. A sensitivity is integrated to find the gain, and then a spline is
/// fitted to that gain. The spline report compares the spline with the integrated gain, so it cannot see an error in
/// the integration. A gain curve is not integrated, and has only the first report.
///
/// Missing the tolerance is not a failure in either case. The result is the best that construction could do, and this
/// says how good it is.
template <typename t_spline_report_t> struct gain_quality_report_t
{
    using spline_report_t = t_spline_report_t;
    using scalar_t = spline_report_t::scalar_t;
    using integration_error_t = quadrature::mean_error_t<scalar_t>;

    spline_report_t spline;

    /// largest estimated gain error from integration that stopped early; not present if all of it settled
    std::optional<integration_error_t> integration_error{};

    /// returns the integration error if it exceeds the tolerance requested of the spline
    constexpr auto excessive_integration_error() const noexcept -> std::optional<integration_error_t>
    {
        return find_excessive_integration_error(integration_error, spline.requested_tolerance);
    }

    constexpr auto operator==(gain_quality_report_t const&) const noexcept -> bool = default;
};

} // namespace crv::pipeline::configuration::construction
