// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/curves/authored_curve.hpp>
#include <crv/ui/qt/lib.hpp>
#include <string>

namespace crv::qt {

/// translates the reason that an authored config has no curve
///
/// Authored parameters are named as the inspector shows them.
qt_ui_api auto authored_curve_error_message(model::curves::authored_curve_error_t const& error) -> std::string;

} // namespace crv::qt
