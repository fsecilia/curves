// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/ui/qt/curve_preview.hpp>
#include <crv/ui/qt/lib.hpp>

namespace crv::qt {

/// builds the target of the active curve for previewing, or a translated reason that its config has none
///
/// This is the same shaped and interpreted function that applying the config would fit, but it stops there. A target
/// that the runtime spline cannot represent still has a preview.
qt_ui_api auto create_curve_preview(model::curves_t const& curves) -> curve_preview_t;

} // namespace crv::qt
