// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/fixed/io.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/spline/construction/curve_target_error.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/spline/construction/spline/amr/refinement_report.hpp>
#include <concepts>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <ostream>
#include <string_view>
#include <utility>

namespace crv::accuracy {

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
        case final_gain_decreasing: return "final_gain_decreasing";
    }
    std::unreachable();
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

// writes one interval's sampled error and the tolerance it was held to
template <std::floating_point scalar_t, is_fixed x_t>
auto write_interval_error(std::ostream& diagnostics, spline::interval_error_t<scalar_t, x_t> const& error) -> void
{
    diagnostics << error.metric_error << "; effective tolerance " << error.effective_tolerance << "; interval ["
                << error.left.value << " (" << from_fixed<scalar_t>(error.left) << "), " << error.right.value << " ("
                << from_fixed<scalar_t>(error.right) << ")]\n";
}

// describes how refinement finished for a constructed spline
//
// A spline above its tolerance is still valid to measure, so this does not affect the exit status.
template <std::floating_point scalar_t, is_fixed x_t>
auto report_refinement(std::ostream& diagnostics, spline::refinement_report_t<scalar_t, x_t> const& report) -> void
{
    auto const& counts = report.counts;
    auto const precision = diagnostics.precision(std::numeric_limits<scalar_t>::max_digits10);

    diagnostics << "Spline refinement: requested tolerance " << report.requested_tolerance << "; segments "
                << counts.total() << "; meets_requested_tolerance " << counts.meets_requested_tolerance
                << "; meets_effective_tolerance " << counts.meets_effective_tolerance << "; no_interior_midpoint "
                << counts.no_interior_midpoint << "; children_below_min_width " << counts.children_below_min_width
                << "; segment_budget_exhausted " << counts.segment_budget_exhausted << '\n';
    if (report.max_error)
    {
        diagnostics << "Largest sampled gain error: ";
        write_interval_error(diagnostics, *report.max_error);
    }
    if (report.excess)
    {
        auto const& excess = *report.excess;
        diagnostics << "Warning: " << counts.above_effective_tolerance()
                    << " segments exceed their effective tolerance; enclosing range [" << excess.left.value << " ("
                    << from_fixed<scalar_t>(excess.left) << "), " << excess.right.value << " ("
                    << from_fixed<scalar_t>(excess.right) << ")]; largest sampled gain error among them: ";
        write_interval_error(diagnostics, excess.worst);
    }

    diagnostics.precision(precision);
}

// aborts the entire run on an authored evaluation, quadrature, target, polynomial, or residual failure
//
// Only failures in the given scalar and fixed types are handled. Every other exception propagates.
template <std::floating_point scalar_t, is_fixed x_t> struct curve_accuracy_boundary_t
{
    std::ostream& diagnostics;

    template <typename run_t> auto operator()(run_t const& run) const -> int
    {
        try
        {
            return run();
        }
        catch (shaping::curve_evaluation_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: " << error_name(diagnostic.reason) << "; sample input "
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << diagnostic.coordinate
                        << '\n';
            return EXIT_FAILURE;
        }
        catch (quadrature::rule_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: quadrature " << operation_name(diagnostic.operation) << ' '
                        << error_name(diagnostic.reason) << "; interval ["
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << diagnostic.left << ", "
                        << diagnostic.right << "]\n";
            return EXIT_FAILURE;
        }
        catch (quadrature::adaptive_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: adaptive quadrature " << error_name(diagnostic.reason)
                        << "; interval [" << std::setprecision(std::numeric_limits<scalar_t>::max_digits10)
                        << diagnostic.left << ", " << diagnostic.right << "]\n";
            return EXIT_FAILURE;
        }
        catch (quadrature::antiderivative_cache_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: antiderivative cache " << error_name(diagnostic.reason)
                        << "; segment [" << std::setprecision(std::numeric_limits<scalar_t>::max_digits10)
                        << diagnostic.left << ", " << diagnostic.right << "]\n";
            return EXIT_FAILURE;
        }
        catch (quadrature::antiderivative_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: antiderivative " << operation_name(diagnostic.operation) << ' '
                        << error_name(diagnostic.reason) << "; input "
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << diagnostic.coordinate
                        << '\n';
            return EXIT_FAILURE;
        }
        catch (spline::curve_target_exception_t<scalar_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: curve target " << operation_name(diagnostic.operation) << ' '
                        << error_name(diagnostic.reason) << "; input "
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << diagnostic.coordinate
                        << '\n';
            return EXIT_FAILURE;
        }
        catch (spline::segment_polynomial_exception_t<scalar_t, x_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: segment polynomial " << error_name(diagnostic.reason);
            if (diagnostic.degree) diagnostics << "; degree " << *diagnostic.degree;
            diagnostics << "; interval [" << std::setprecision(std::numeric_limits<scalar_t>::max_digits10)
                        << diagnostic.left.value << " (" << from_fixed<scalar_t>(diagnostic.left) << "), "
                        << diagnostic.right.value << " (" << from_fixed<scalar_t>(diagnostic.right) << ")]\n";
            return EXIT_FAILURE;
        }
        catch (spline::residual_exception_t<scalar_t, x_t> const& exception)
        {
            auto const& diagnostic = exception.diagnostic();
            diagnostics << "Curve accuracy run aborted: residual " << error_name(diagnostic.reason) << "; value "
                        << std::setprecision(std::numeric_limits<scalar_t>::max_digits10) << diagnostic.value;
            if (diagnostic.sample)
            {
                diagnostics << "; sample " << diagnostic.sample->value << " ("
                            << from_fixed<scalar_t>(*diagnostic.sample) << ")";
            }
            diagnostics << "; interval [" << diagnostic.left.value << " (" << from_fixed<scalar_t>(diagnostic.left)
                        << "), " << diagnostic.right.value << " (" << from_fixed<scalar_t>(diagnostic.right) << ")]\n";
            return EXIT_FAILURE;
        }
    }
};

} // namespace crv::accuracy
