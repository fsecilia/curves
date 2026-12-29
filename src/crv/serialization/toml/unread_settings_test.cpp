// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "unread_settings.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <ostream>
#include <string_view>

namespace crv::serialization::tomlpp {

static auto operator<<(std::ostream& out, unread_setting_t const& src) -> std::ostream&
{
    return out << "{.path = " << src.path << ", .line = " << src.line << "}";
}

namespace {

struct serialization_tomlpp_unread_settings_test_t : Test
{
    toml::table const document = toml::parse("root = 1\n"
                                             "[section]\n"
                                             "first = 1\n"
                                             "second = 2\n"
                                             "[empty]\n"
                                             "[empty.nested]\n");
    toml::node const* const root = document.get("root");
    toml::node const* const section = document.get("section");
    toml::node const* const first = document.get_as<toml::table>("section")->get("first");
    toml::node const* const second = document.get_as<toml::table>("section")->get("second");
};

TEST_F(serialization_tomlpp_unread_settings_test_t, accepts_empty_document)
{
    EXPECT_THAT(find_unread_settings({}, {}), IsEmpty());
}

TEST_F(serialization_tomlpp_unread_settings_test_t, accepts_fully_read_document)
{
    EXPECT_THAT(find_unread_settings(document, {root, section, first, second}), IsEmpty());
}

TEST_F(serialization_tomlpp_unread_settings_test_t, finds_setting_at_root)
{
    EXPECT_THAT(find_unread_settings(document, {section, first, second}), ElementsAre(unread_setting_t{"root", 1}));
}

TEST_F(serialization_tomlpp_unread_settings_test_t, finds_setting_in_entered_section)
{
    EXPECT_THAT(
        find_unread_settings(document, {root, section, first}), ElementsAre(unread_setting_t{"section.second", 4}));
}

TEST_F(serialization_tomlpp_unread_settings_test_t, reports_section_that_was_not_entered_once)
{
    EXPECT_THAT(find_unread_settings(document, {root}), ElementsAre(unread_setting_t{"section", 2}));
}

TEST_F(serialization_tomlpp_unread_settings_test_t, orders_by_line)
{
    auto const unordered = toml::parse("z = 1\na = 2\n");
    EXPECT_THAT(find_unread_settings(unordered, {}), ElementsAre(unread_setting_t{"z", 1}, unread_setting_t{"a", 2}));
}

} // namespace
} // namespace crv::serialization::tomlpp
