// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "diagnostic_list.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <exception>
#include <gmock/gmock.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>

namespace crv {
namespace {

// These are at namespace scope so that argument-dependent lookup finds their messages.
template <int_t t_id> struct listed_diagnostic_t
{
    int_t code;

    constexpr auto operator==(listed_diagnostic_t const&) const noexcept -> bool = default;
};

template <int_t id> auto diagnostic_message(listed_diagnostic_t<id> const&) -> std::string
{
    return "failed";
}

struct diagnostic_list_test_t : Test
{
    using first_t = listed_diagnostic_t<1>;
    using middle_t = listed_diagnostic_t<2>;
    using last_t = listed_diagnostic_t<3>;
    using unlisted_t = listed_diagnostic_t<4>;

    using sut_t = diagnostic_list_t<first_t, middle_t, last_t>;

    // errors that are returned come first, in the order given
    static_assert(std::same_as<sut_t::variant_t<>, std::variant<first_t, middle_t, last_t>>);
    static_assert(std::same_as<sut_t::variant_t<int_t, char>, std::variant<int_t, char, first_t, middle_t, last_t>>);

    static_assert(std::same_as<join_diagnostics_t<diagnostic_list_t<first_t>>, diagnostic_list_t<first_t>>);
    static_assert(std::same_as<
        join_diagnostics_t<diagnostic_list_t<first_t>, diagnostic_list_t<middle_t>, diagnostic_list_t<last_t>>, sut_t>);

    struct mock_operation_t
    {
        virtual ~mock_operation_t() = default;
        MOCK_METHOD(int_t, call, ());
    };
    StrictMock<mock_operation_t> mock_operation;

    struct mock_translator_t
    {
        virtual ~mock_translator_t() = default;
        MOCK_METHOD(int_t, call, (first_t), ());
        MOCK_METHOD(int_t, call, (middle_t), ());
        MOCK_METHOD(int_t, call, (last_t), ());
    };
    StrictMock<mock_translator_t> mock_translator;

    static constexpr auto translated = int_t{17};

    auto capture() -> int_t
    {
        return sut_t::capture([this] { return mock_operation.call(); },
            [this](auto const& diagnostic) { return mock_translator.call(diagnostic); });
    }
};

TEST_F(diagnostic_list_test_t, returns_result_of_operation)
{
    EXPECT_CALL(mock_operation, call).WillOnce(Return(5));
    EXPECT_EQ(capture(), 5);
}

TEST_F(diagnostic_list_test_t, result_can_be_move_only)
{
    auto const result = diagnostic_list_t<first_t>::capture(
        [] { return std::make_unique<int_t>(5); }, [](first_t const&) { return std::unique_ptr<int_t>{}; });
    EXPECT_THAT(result, Pointee(5));
}

TEST_F(diagnostic_list_test_t, translates_first_diagnostic)
{
    EXPECT_CALL(mock_operation, call).WillOnce(throw_diagnostic_t{first_t{7}});
    EXPECT_CALL(mock_translator, call(TypedEq<first_t>(first_t{7}))).WillOnce(Return(translated));
    EXPECT_EQ(capture(), translated);
}

TEST_F(diagnostic_list_test_t, translates_middle_diagnostic)
{
    EXPECT_CALL(mock_operation, call).WillOnce(throw_diagnostic_t{middle_t{7}});
    EXPECT_CALL(mock_translator, call(TypedEq<middle_t>(middle_t{7}))).WillOnce(Return(translated));
    EXPECT_EQ(capture(), translated);
}

TEST_F(diagnostic_list_test_t, translates_last_diagnostic)
{
    EXPECT_CALL(mock_operation, call).WillOnce(throw_diagnostic_t{last_t{7}});
    EXPECT_CALL(mock_translator, call(TypedEq<last_t>(last_t{7}))).WillOnce(Return(translated));
    EXPECT_EQ(capture(), translated);
}

TEST_F(diagnostic_list_test_t, unlisted_diagnostic_propagates)
{
    EXPECT_CALL(mock_operation, call).WillOnce(throw_diagnostic_t{unlisted_t{7}});
    EXPECT_THAT([this] { static_cast<void>(capture()); }, throws_diagnostic<unlisted_t>(unlisted_t{7}));
}

TEST_F(diagnostic_list_test_t, unrelated_exception_propagates)
{
    EXPECT_CALL(mock_operation, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));
    EXPECT_THAT([this] { static_cast<void>(capture()); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

TEST_F(diagnostic_list_test_t, diagnostic_nested_in_unrelated_exception_propagates)
{
    EXPECT_CALL(mock_operation, call).WillOnce([]() -> int_t {
        try
        {
            throw diagnostic_exception_t{first_t{7}};
        }
        catch (diagnostic_exception_t<first_t> const&)
        {
            std::throw_with_nested(std::runtime_error{"unrelated failure"});
        }
    });
    EXPECT_THAT([this] { static_cast<void>(capture()); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

} // namespace
} // namespace crv
