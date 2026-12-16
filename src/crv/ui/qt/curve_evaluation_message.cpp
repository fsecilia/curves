// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_evaluation_message.hpp"
#include <crv/i18n.hpp>
#include <stdexcept>

namespace crv::qt {

auto curve_evaluation_reason_message(shaping::curve_evaluation_error_t reason) -> std::string
{
    using enum shaping::curve_evaluation_error_t;
    switch (reason)
    {
        case negative_finite_result: return CRV_TR_C("CurveEvaluation", "Negative result.");
        case negative_infinity: return CRV_TR_C("CurveEvaluation", "Negative infinity.");
        case nan: return CRV_TR_C("CurveEvaluation", "Not a number.");
        case unexpected_positive_infinity: return CRV_TR_C("CurveEvaluation", "Unexpected positive infinity.");
        case positive_infinite_primal: return CRV_TR_C("CurveEvaluation", "Positive infinite primal value.");
        case nonfinite_derivative: return CRV_TR_C("CurveEvaluation", "Nonfinite derivative.");
        case nonfinite_input_tangent: return CRV_TR_C("CurveEvaluation", "Nonfinite input tangent.");
        case input_outside_domain: return CRV_TR_C("CurveEvaluation", "The input is outside the curve's domain.");
    }
    throw std::logic_error{"unknown curve evaluation error"};
}

} // namespace crv::qt
