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
    using enum status_source_t;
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
    EXPECT_EQ(status_message_markup(last_action, {}), "");
}

TEST_F(status_message_markup_test_t, information_has_no_heading)
{
    EXPECT_EQ(plain(status_message_markup(last_action, {.text = "note"})), "note");
}

TEST_F(status_message_markup_test_t, error_without_text_keeps_its_heading)
{
    EXPECT_EQ(plain(status_message_markup(last_action, {.text = {}, .severity = error})), "Error (last action)");
}

TEST_F(status_message_markup_test_t, warning_and_error_have_different_colors)
{
    auto const colored = [](status_severity_t severity, char const* color) {
        return status_message_markup(preview, {.text = "text", .severity = severity}).contains(color);
    };
    EXPECT_TRUE(colored(warning, "#ffb454") && colored(error, "#ffb4a9"));
}

TEST_F(status_message_markup_test_t, preserves_text_that_looks_like_markup)
{
    EXPECT_EQ(plain(status_message_markup(last_action, {.text = "<b>a & b</b> &lt;"})), "<b>a & b</b> &lt;");
}

TEST_F(status_message_markup_test_t, preserves_lines_and_repeated_spaces)
{
    EXPECT_EQ(plain(status_message_markup(last_action, {.text = "a  b\n\n  c"})), "a  b\n\n  c");
}

TEST_F(status_message_markup_test_t, concatenated_messages_start_on_their_own_lines)
{
    EXPECT_EQ(plain(status_message_markup(last_action, {.text = "note"})
                  + status_message_markup(preview, {.text = "detail", .severity = warning})),
        "note\nWarning (current preview)\ndetail");
}

struct heading_case_t
{
    char const* name;
    status_source_t source;
    status_severity_t severity;
    char const* heading;
};

struct status_message_heading_test_t : status_message_markup_test_t, WithParamInterface<heading_case_t>
{};

TEST_P(status_message_heading_test_t, names_severity_and_source)
{
    auto const& param = GetParam();
    auto const markup = status_message_markup(param.source, {.text = "detail", .severity = param.severity});

    EXPECT_EQ(plain(markup), param.heading + QString{"\ndetail"});
}

heading_case_t const heading_cases[] = {
    {"last_action_error", status_source_t::last_action, status_severity_t::error, "Error (last action)"},
    {"applied_curve_warning", status_source_t::applied_curve, status_severity_t::warning,
        "Warning (last applied curve)"},
    {"preview_warning", status_source_t::preview, status_severity_t::warning, "Warning (current preview)"},
    {"preview_error", status_source_t::preview, status_severity_t::error, "Error (current preview)"},
    {"graph_error", status_source_t::graph, status_severity_t::error, "Error (graph)"},
};
INSTANTIATE_TEST_SUITE_P(
    sources, status_message_heading_test_t, ValuesIn(heading_cases), test_name_generator_t<heading_case_t>{});

} // namespace
} // namespace crv::qt
