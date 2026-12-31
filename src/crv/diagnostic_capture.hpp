// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <type_traits>
#include <utility>

namespace crv {

/// runs an operation, and turns the diagnostics it is known to throw into results
///
/// This belongs at a boundary that reports failure in its result. The boundary lists the diagnostics that it handles.
/// Every other exception propagates unchanged, including a listed diagnostic nested in an unrelated one, which belongs
/// to whoever wrapped it.
///
/// \tparam diagnostics_t every diagnostic to handle; matching is exact, so other precisions and formats are not
/// \param operation called as operation(); its result is returned if nothing is thrown
/// \param translate called as translate(diagnostic); must return what operation returns
template <typename diagnostic_t, typename... diagnostics_t, typename operation_t, typename translate_t>
auto capture_diagnostics(operation_t&& operation, translate_t&& translate) -> std::invoke_result_t<operation_t&>
{
    try
    {
        if constexpr (sizeof...(diagnostics_t) == 0) return operation();
        else return capture_diagnostics<diagnostics_t...>(operation, translate);
    }
    catch (diagnostic_exception_t<diagnostic_t> const& exception)
    {
        return translate(exception.diagnostic());
    }
}

} // namespace crv
