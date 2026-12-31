// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview_construction.hpp"
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/ui/qt/target_diagnostic_message.hpp>
#include <utility>
#include <variant>

namespace crv::qt {

auto create_curve_preview(model::curves_t const& curves) -> curve_preview_t
{
    auto target = pipeline::configuration::retained_target_composition_t::create_builder()(curves);
    if (!target)
    {
        return {curve_preview_failure_t{
            std::visit([](auto const& detail) { return target_diagnostic_message(detail); }, target.error().detail)}};
    }
    return {previewed_target_t{*std::move(target)}};
}

} // namespace crv::qt
