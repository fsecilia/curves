// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/ui/qt/lib.hpp>
#include <string>

namespace crv::qt {

/// translates an evaluation failure reason without inferring its numerical cause
qt_ui_api auto curve_evaluation_reason_message(shaping::curve_evaluation_error_t reason) -> std::string;

} // namespace crv::qt
