// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <type_traits>
#include <variant>

namespace crv {

namespace detail {

template <typename diagnostic_t, typename... diagnostics_t, typename operation_t, typename translate_t>
auto capture_diagnostics(operation_t& operation, translate_t& translate) -> std::invoke_result_t<operation_t&>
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

} // namespace detail

/// names every diagnostic that an operation is known to throw
///
/// A boundary that reports failure in its result needs this list twice. It catches these diagnostics, and its error
/// must be able to hold them. Both come from here, so they cannot disagree.
///
/// The list is deliberate. A diagnostic that is missing from it is one that the operation should never throw, and it
/// propagates like any other bug. Catching a common base would hide that, and would lose the type of the diagnostic.
template <typename... diagnostics_t> struct diagnostic_list_t
{
    static_assert(sizeof...(diagnostics_t) > 0);

    /// holds any diagnostic in the list, or an error that is returned rather than thrown
    template <typename... returned_t> using variant_t = std::variant<returned_t..., diagnostics_t...>;

    /// runs an operation, and turns the listed diagnostics into results
    ///
    /// Every other exception propagates unchanged. This includes a listed diagnostic nested in an unrelated exception,
    /// which belongs to whoever wrapped it. Matching is exact, so another precision or format is not in the list.
    ///
    /// \param operation called as operation(); its result is returned if nothing is thrown
    /// \param translate called as translate(diagnostic); must return what operation returns
    template <typename operation_t, typename translate_t>
    static auto capture(operation_t&& operation, translate_t&& translate) -> std::invoke_result_t<operation_t&>
    {
        return detail::capture_diagnostics<diagnostics_t...>(operation, translate);
    }
};

namespace detail {

template <typename... lists_t> struct join_diagnostics_f;

template <typename... diagnostics_t> struct join_diagnostics_f<diagnostic_list_t<diagnostics_t...>>
{
    using type = diagnostic_list_t<diagnostics_t...>;
};

template <typename... left_t, typename... right_t, typename... lists_t>
struct join_diagnostics_f<diagnostic_list_t<left_t...>, diagnostic_list_t<right_t...>, lists_t...>
    : join_diagnostics_f<diagnostic_list_t<left_t..., right_t...>, lists_t...>
{};

} // namespace detail

/// joins the lists of operations that share a boundary
template <typename... lists_t> using join_diagnostics_t = detail::join_diagnostics_f<lists_t...>::type;

} // namespace crv
