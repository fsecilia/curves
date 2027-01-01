// SPDX-License-Identifier: MIT

/// \file
/// \brief translates every reason that a mathematical target cannot be built or evaluated
///
/// Applying a curve and previewing it fail for the same reasons, up to the finished target. They share these
/// translations, so the same diagnostic always reads the same.
///
/// There is one overload for each diagnostic. A consumer that visits an error does not compile until every diagnostic
/// that it can hold has one.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/target/curve_target_error.hpp>
#include <crv/ui/qt/lib.hpp>
#include <QString>

namespace crv::qt {

/// precision that production targets are evaluated in
using target_scalar_t = pipeline::configuration::target_composition_t::scalar_t;

// authored config
qt_ui_api auto target_diagnostic_message(model::construction::curve_admission_error_t error) -> QString;
qt_ui_api auto target_diagnostic_message(model::authored_curve_error_t const& error) -> QString;
qt_ui_api auto target_diagnostic_message(model::construction::common_input_error_t error) -> QString;
qt_ui_api auto target_diagnostic_message(model::construction::common_output_error_t error) -> QString;

// shaped curve
qt_ui_api auto target_diagnostic_message(shaping::critical_point_error_t const& error) -> QString;
qt_ui_api auto target_diagnostic_message(shaping::curve_evaluation_diagnostic_t<target_scalar_t> const& error)
    -> QString;

// integration
qt_ui_api auto target_diagnostic_message(quadrature::partition_error_t<target_scalar_t> const& error) -> QString;
qt_ui_api auto target_diagnostic_message(quadrature::rule_error_t<target_scalar_t> const& error) -> QString;
qt_ui_api auto target_diagnostic_message(quadrature::adaptive_error_t<target_scalar_t> const& error) -> QString;
qt_ui_api auto target_diagnostic_message(quadrature::antiderivative_cache_error_t<target_scalar_t> const& error)
    -> QString;

// finished target
qt_ui_api auto target_diagnostic_message(quadrature::antiderivative_error_t<target_scalar_t> const& error) -> QString;
qt_ui_api auto target_diagnostic_message(target::curve_target_error_t<target_scalar_t> const& error) -> QString;

} // namespace crv::qt
