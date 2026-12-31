// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_quality_report.hpp"
#include <crv/test/test.hpp>

namespace crv::pipeline::configuration::construction {
namespace {

struct spline_report_t
{
    using scalar_t = float_t;

    scalar_t requested_tolerance;

    constexpr auto operator==(spline_report_t const&) const noexcept -> bool = default;
};

using sut_t = gain_quality_report_t<spline_report_t>;
using integration_error_t = sut_t::integration_error_t;

constexpr auto make_report(float_t integration_error) -> sut_t
{
    return {
        .spline = {.requested_tolerance = 0.25},
        .integration_error = integration_error_t{.error = integration_error, .coordinate = 3.0},
    };
}

// settled integration has no error to report, whatever the tolerance
static_assert(!sut_t{.spline = {.requested_tolerance = 0.0}}.excessive_integration_error());

// stopping early is not worth reporting within the spline's tolerance
static_assert(!make_report(0.0).excessive_integration_error());
static_assert(!make_report(0.25).excessive_integration_error());

static_assert(make_report(0.5).excessive_integration_error() == integration_error_t{.error = 0.5, .coordinate = 3.0});

} // namespace
} // namespace crv::pipeline::configuration::construction
