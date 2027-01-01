// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "status_message_markup.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QTextDocument>

namespace crv::qt {
namespace {

struct status_message_markup_test_t : Test
{
    using enum status_severity_t;

    test_app_t const& test_app = test_app_t::instance();
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    // text that a user reads and copies
    static auto plain(QString const& markup) -> QString
    {
        auto document = QTextDocument{};
        document.setHtml(markup);
        return document.toPlainText();
    }
};

TEST_F(status_message_markup_test_t, information_without_text_is_empty)
{
    EXPECT_EQ(status_message_markup({}), "");
}

TEST_F(status_message_markup_test_t, information_has_no_heading)
{
    EXPECT_EQ(plain(status_message_markup({.text = "note"})), "note");
}

TEST_F(status_message_markup_test_t, error_without_text_keeps_its_heading)
{
    EXPECT_EQ(plain(status_message_markup({.text = {}, .severity = error})), "Error");
}

TEST_F(status_message_markup_test_t, warning_and_error_have_different_colors)
{
    auto const colored = [](status_severity_t severity, char const* color) {
        return status_message_markup({.text = "text", .severity = severity}).contains(color);
    };
    EXPECT_TRUE(colored(warning, "#ffb454") && colored(error, "#ffb4a9"));
}

TEST_F(status_message_markup_test_t, preserves_text_that_looks_like_markup)
{
    EXPECT_EQ(plain(status_message_markup({.text = "<b>a & b</b> &lt;"})), "<b>a & b</b> &lt;");
}

TEST_F(status_message_markup_test_t, preserves_lines_and_repeated_spaces)
{
    EXPECT_EQ(plain(status_message_markup({.text = "a  b\n\n  c"})), "a  b\n\n  c");
}

TEST_F(status_message_markup_test_t, concatenated_messages_start_on_their_own_lines)
{
    EXPECT_EQ(
        plain(status_message_markup({.text = "note"}) + status_message_markup({.text = "detail", .severity = warning})),
        "note\nWarning\ndetail");
}

TEST_F(status_message_markup_test_t, warning_has_heading)
{
    EXPECT_EQ(plain(status_message_markup({.text = "detail", .severity = warning})), "Warning\ndetail");
}

TEST_F(status_message_markup_test_t, error_has_heading)
{
    EXPECT_EQ(plain(status_message_markup({.text = "detail", .severity = error})), "Error\ndetail");
}

} // namespace
} // namespace crv::qt
