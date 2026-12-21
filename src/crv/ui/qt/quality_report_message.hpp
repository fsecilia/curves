// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/status_message.hpp>
#include <optional>

namespace crv::qt {

/// describes an applied curve that falls short of its requested tolerance
///
/// Returns nothing when every segment meets the requested tolerance. Needing the rounding-noise allowance is only
/// information. Exceeding the tolerance even with the allowance is a warning, because the curve is applied anyway.
///
/// The errors are maxima over sampled points, so the text calls them sampled and never a bound. The range of a warning
/// only encloses the affected segments, so the text does not blame everything inside it.
qt_ui_api auto quality_report_message(pipeline::configuration::compiler_t::quality_report_t const& report)
    -> std::optional<status_message_t>;

} // namespace crv::qt
