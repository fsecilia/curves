// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_model.hpp"
#include <utility>

namespace crv::qt {

auto curve_preview_model_t::publish(curve_preview_t preview) -> void
{
    preview_ = std::move(preview);
    emit previewChanged();
}

} // namespace crv::qt
