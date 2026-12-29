// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_construction.hpp"
#include <crv/tuple.hpp>
#include <crv/ui/qt/authored_curve_message.hpp>
#include <cstddef>
#include <utility>

namespace crv::qt {

auto create_curve_preview(model::curves_t const& curves) -> curve_preview_t
{
    auto result = curve_preview_t{};
    tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), [&](auto const& curve_config) {
        auto curve = model::curves::create_composed_curve<float_t>(curve_config.specific);
        if (curve) result.state = *std::move(curve);
        else
        {
            result.state = curve_preview_failure_t{QString::fromStdString(authored_curve_error_message(curve.error()))};
        }
    });
    return result;
}

} // namespace crv::qt
