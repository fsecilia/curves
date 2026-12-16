// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/ui/graph_sampler.hpp>
#include <crv/ui/qt/lib.hpp>
#include <string>

namespace crv::qt {

/// translates a rejected graph sample without attributing it to an evaluator exception
qt_ui_api auto graph_sample_reason_message(ui::graph_sample_error_t reason) -> std::string;

} // namespace crv::qt
