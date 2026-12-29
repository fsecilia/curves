// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/ui/qt/curve_preview.hpp>
#include <crv/ui/qt/lib.hpp>

namespace crv::qt {

/// creates a preview of the active curve, or a translated reason that its config has none
///
/// \pre active selects an existing curve
qt_ui_api auto create_curve_preview(model::curves_t const& curves) -> curve_preview_t;

} // namespace crv::qt
