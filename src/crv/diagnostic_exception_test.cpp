// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "diagnostic_exception.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <exception>
#include <gmock/gmock.h>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace crv {
namespace {

// These are at namespace scope so that argument-dependent lookup finds their messages.
struct diagnostic_t
{
    int_t code;

    constexpr auto operator==(diagnostic_t const&) const noexcept -> bool = default;
};

// never thrown, so it needs no message
struct other_diagnostic_t
{
    int_t code;
};

auto diagnostic_message(diagnostic_t const& diagnostic) -> std::string
{
    return "failed with code " + std::to_string(diagnostic.code);
}

struct diagnostic_exception_test_t : Test
{
    using exception_t = diagnostic_exception_t<diagnostic_t>;
    using other_exception_t = diagnostic_exception_t<other_diagnostic_t>;

    static constexpr auto diagnostic = diagnostic_t{73};

    static_assert(std::derived_from<exception_t, std::runtime_error>);
    static_assert(std::is_nothrow_copy_constructible_v<exception_t>);

    // a diagnostic never becomes an exception implicitly
    static_assert(!std::convertible_to<diagnostic_t, exception_t>);

    [[noreturn]] static auto fail() -> void { throw exception_t{diagnostic}; }
};

TEST_F(diagnostic_exception_test_t, preserves_diagnostic)
{
    EXPECT_THAT(fail, throws_diagnostic<diagnostic_t>(diagnostic));
}

TEST_F(diagnostic_exception_test_t, standard_base_reports_diagnostic_message)
{
    EXPECT_THAT(fail, ThrowsMessage<std::exception>("failed with code 73"));
}

TEST_F(diagnostic_exception_test_t, handler_for_another_diagnostic_does_not_match)
{
    auto const guarded = [] {
        try
        {
            fail();
        }
        catch (other_exception_t const&)
        {}
    };
    EXPECT_THAT(guarded, throws_diagnostic<diagnostic_t>(diagnostic));
}

} // namespace
} // namespace crv
