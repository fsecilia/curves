// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/io.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/spline/construction/error.hpp>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace crv::accuracy {

// preserves the evaluator's diagnostic vocabulary in command-line output
inline auto error_name(shaping::curve_evaluation_error_t reason) -> std::string_view
{
    using enum shaping::curve_evaluation_error_t;
    switch (reason)
    {
        case negative_finite_result: return "negative_finite_result";
        case negative_infinity: return "negative_infinity";
        case nan: return "nan";
        case unexpected_positive_infinity: return "unexpected_positive_infinity";
        case positive_infinite_primal: return "positive_infinite_primal";
        case nonfinite_derivative: return "nonfinite_derivative";
        case nonfinite_input_tangent: return "nonfinite_input_tangent";
        case input_outside_domain: return "input_outside_domain";
    }
    throw std::logic_error{"unknown curve evaluation error"};
}

// identifies explicit spline construction failures by their reason code
inline auto error_name(spline::spline_construction_error_reason_t reason) -> std::string_view
{
    using enum spline::spline_construction_error_reason_t;
    switch (reason)
    {
        case invalid_seed_partition: return "invalid_seed_partition";
        case segment_budget_exhausted: return "segment_budget_exhausted";
        case minimum_interval_width: return "minimum_interval_width";
        case gain_anchor_not_representable: return "gain_anchor_not_representable";
        case segment_not_representable: return "segment_not_representable";
        case locator_not_representable: return "locator_not_representable";
        case tangent_not_representable: return "tangent_not_representable";
    }
    throw std::logic_error{"unknown spline construction error"};
}

// reports an explicit construction failure separately from an evaluation exception
template <typename x_t>
auto report_construction_failure(std::ostream& diagnostics, spline::spline_construction_error_t<x_t> const& error)
    -> int
{
    diagnostics << "Spline construction failed: " << error_name(error.reason) << "; interval [" << error.left.value
                << " (" << error.left << "), " << error.right.value << " (" << error.right << ")]\n";
    return EXIT_FAILURE;
}

// aborts the entire run on an authored evaluation failure; unrelated exceptions remain unrelated failures
template <typename scalar_t> struct curve_accuracy_boundary_t
{
    std::ostream& diagnostics;

    template <typename run_t> auto operator()(run_t const& run) const -> int
    {
        try
        {
            return run();
        }
        catch (shaping::curve_evaluation_exception_t<scalar_t> const& error)
        {
            diagnostics << "Curve accuracy run aborted: " << error_name(error.reason) << "; sample input "
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << error.coordinate << '\n';
            return EXIT_FAILURE;
        }
    }
};

} // namespace crv::accuracy
