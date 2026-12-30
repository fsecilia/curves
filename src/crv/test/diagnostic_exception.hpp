// SPDX-License-Identifier: MIT

/// \file
/// \brief gmock support for diagnostics carried by exceptions
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <utility>

namespace crv {

/// matches a callable that throws exactly the exception for diagnostic_t, carrying a matching diagnostic
///
/// The matcher may be a plain diagnostic, which is compared by equality.
template <typename diagnostic_t> auto throws_diagnostic(Matcher<diagnostic_t const&> matcher)
{
    using exception_t = diagnostic_exception_t<diagnostic_t>;
    return Throws<exception_t>(Property("diagnostic", &exception_t::diagnostic, std::move(matcher)));
}

/// mock action that stores a diagnostic and constructs its exception when the mock is called
template <typename diagnostic_t> struct throw_diagnostic_t
{
    diagnostic_t diagnostic;

    template <typename result_t, typename... args_t> operator Action<result_t(args_t...)>() const
    {
        return [diagnostic = diagnostic] [[noreturn]] (
                   args_t...) -> result_t { throw diagnostic_exception_t{diagnostic}; };
    }
};

} // namespace crv
