// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics that building, evaluating, and fitting a target can throw
///
/// Each stage lists only its own. The errors that cannot happen, because a composition root or policy proves them
/// impossible, are left out so that they still propagate.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_list.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/target/curve_target_error.hpp>
#include <concepts>

namespace crv::pipeline::configuration::construction {

/// thrown by evaluating a target, whether or not it is finished
template <std::floating_point scalar_t>
using target_evaluation_diagnostics_t
    = diagnostic_list_t<shaping::curve_evaluation_diagnostic_t<scalar_t>, quadrature::rule_error_t<scalar_t>,
        quadrature::antiderivative_error_t<scalar_t>, target::curve_target_error_t<scalar_t>>;

/// thrown by building a target, which also evaluates it
template <std::floating_point scalar_t>
using target_construction_diagnostics_t = join_diagnostics_t<target_evaluation_diagnostics_t<scalar_t>,
    diagnostic_list_t<shaping::critical_point_error_t, quadrature::partition_error_t<scalar_t>,
        quadrature::adaptive_error_t<scalar_t>, quadrature::antiderivative_cache_error_t<scalar_t>>>;

/// thrown by fitting a spline to a target, apart from what evaluating the target throws
template <std::floating_point scalar_t, is_fixed x_t>
using gain_fitting_diagnostics_t
    = diagnostic_list_t<spline::segment_polynomial_error_t<scalar_t, x_t>, spline::residual_error_t<scalar_t, x_t>>;

} // namespace crv::pipeline::configuration::construction
