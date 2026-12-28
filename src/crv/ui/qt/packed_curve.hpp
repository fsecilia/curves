// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/qt/curve_preview.hpp>
#include <crv/ui/qt/lib.hpp>
#include <QVariant>

namespace crv::qt {

qt_ui_api auto pack_curve(composed_curve_t const& curve) -> QVariant;

/// \pre variant contains valid value
qt_ui_api auto unpack_curve(QVariant const& variant) -> composed_curve_t;

/// packs the whole preview state into one value, so it crosses into qml coherently
qt_ui_api auto pack_curve_preview(curve_preview_t const& preview) -> QVariant;

/// recovers a preview from any variant
///
/// An empty variant means that no preview is available. A variant of any other type did not come from
/// pack_curve_preview(), so it is reported as a failure that names the type.
qt_ui_api auto unpack_curve_preview(QVariant const& variant) -> curve_preview_t;

} // namespace crv::qt
