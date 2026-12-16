// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sample_message.hpp"
#include <crv/i18n.hpp>
#include <stdexcept>

namespace crv::qt {

auto graph_sample_reason_message(ui::graph_sample_error_t reason) -> std::string
{
    using enum ui::graph_sample_error_t;
    switch (reason)
    {
        case invalid_range: return CRV_TR_C("GraphWidget", "Graph sampling range is not representable.");
        case nonfinite_primal: return CRV_TR_C("GraphWidget", "Curve returned a nonfinite value.");
        case nonfinite_tangent: return CRV_TR_C("GraphWidget", "Curve returned a nonfinite derivative.");
    }
    throw std::logic_error{"unknown graph sample error"};
}

} // namespace crv::qt
