// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/graph_sampler.hpp>
#include <crv/ui/qt/lib.hpp>
#include <crv/ui/qt/target_diagnostic_message.hpp>
#include <QString>

namespace crv::qt {

/// says what the coordinate of a failed curve evaluation can be
enum class curve_input_t : uint8_t
{
    sampled, // the graph asked for it
    sampled_or_integrated, // or quadrature chose it, while integrating toward one that the graph asked for
};

/// translates the reason that a graph has no samples
///
/// This never reads like a construction failure, since the target is still valid. If the curve is integrated, the input
/// at which it failed may be a quadrature node, so the text does not claim that it was sampled.
qt_ui_api auto graph_sample_failure_message(
    ui::graph_sample_failure_t<target_scalar_t> const& failure, curve_input_t curve_input) -> QString;

} // namespace crv::qt
