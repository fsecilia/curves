// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_status.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/quality_report_message.hpp>

namespace crv::qt {
namespace {

struct session_status_test_t : Test
{
    using report_t = session_status_t::quality_report_t;
    using x_t = report_t::spline_report_t::x_t;
    using outcome_t = spline::interval_outcome_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    static auto make_report(outcome_t outcome, report_t::scalar_t metric_error) -> report_t
    {
        auto result = report_t{.spline = {.requested_tolerance = 0.25}};
        result.spline.record(
            outcome, {.left = x_t{2}, .right = x_t{4}, .metric_error = metric_error, .effective_tolerance = 0.375});
        return result;
    }

    report_t const converged = make_report(outcome_t::meets_requested_tolerance, 0.125);
    report_t const effective = make_report(outcome_t::meets_effective_tolerance, 0.3125);
    report_t const limited = make_report(outcome_t::segment_budget_exhausted, 0.5);
    std::optional<status_message_t> const warning = quality_report_message(limited);

    status_message_t const empty{};

    static auto unsaved(QString const& detail) -> status_message_t
    {
        return {.text = "The applied settings could not be saved." + detail, .severity = status_severity_t::error};
    }

    session_status_t sut;
};

TEST_F(session_status_test_t, starts_without_message)
{
    EXPECT_EQ(sut.message(), empty);
}

TEST_F(session_status_test_t, starts_without_diagnostic)
{
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

TEST_F(session_status_test_t, shows_info)
{
    sut.show_info("note");
    EXPECT_EQ(sut.message(), status_message_t{.text = "note"});
}

TEST_F(session_status_test_t, shows_error)
{
    sut.show_error("failure");
    EXPECT_EQ(sut.message(), (status_message_t{.text = "failure", .severity = status_severity_t::error}));
}

//
// application
//

TEST_F(session_status_test_t, application_replaces_earlier_error)
{
    sut.show_error("failure");
    sut.show_applied(converged);
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_test_t, converged_application_says_nothing)
{
    sut.show_applied(converged);
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_test_t, effective_application_informs)
{
    sut.show_applied(effective);
    EXPECT_EQ(sut.diagnostic(), quality_report_message(effective));
}

TEST_F(session_status_test_t, limited_application_warns)
{
    sut.show_applied(limited);
    EXPECT_EQ(sut.diagnostic(), warning);
}

TEST_F(session_status_test_t, limited_application_has_no_message)
{
    sut.show_applied(limited);
    EXPECT_EQ(sut.message(), empty);
}

//
// failure to save
//

TEST_F(session_status_test_t, warning_survives_save_failure)
{
    sut.show_applied(limited);
    sut.show_save_failure("disk full");
    EXPECT_EQ(sut.diagnostic(), warning);
}

TEST_F(session_status_test_t, save_failure_reports_detail)
{
    sut.show_applied(limited);
    sut.show_save_failure("disk full");
    EXPECT_EQ(sut.save_failure(), unsaved("\ndisk full"));
}

TEST_F(session_status_test_t, save_failure_without_detail_has_no_blank_line)
{
    sut.show_applied(converged);
    sut.show_save_failure({});
    EXPECT_EQ(sut.save_failure(), unsaved({}));
}

TEST_F(session_status_test_t, save_failure_is_not_a_message)
{
    sut.show_applied(converged);
    sut.show_save_failure("disk full");
    EXPECT_EQ(sut.message(), empty);
}

TEST_F(session_status_test_t, saving_clears_earlier_save_failure)
{
    sut.show_save_failure("disk full");
    sut.show_applied(converged);
    sut.show_saved();
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_test_t, saving_keeps_warning)
{
    sut.show_applied(limited);
    sut.show_saved();
    EXPECT_EQ(sut.diagnostic(), warning);
}

TEST_F(session_status_test_t, later_save_failure_replaces_earlier_one)
{
    sut.show_save_failure("disk full");
    sut.show_save_failure("read only");
    EXPECT_EQ(sut.save_failure(), unsaved("\nread only"));
}

struct save_failure_case_t
{
    char const* name;
    void (*operate)(session_status_t& status);
};

struct session_status_save_failure_test_t : session_status_test_t, WithParamInterface<save_failure_case_t>
{};

// nothing here saves the settings
TEST_P(session_status_save_failure_test_t, outlasts_operation)
{
    sut.show_save_failure("disk full");
    GetParam().operate(sut);
    EXPECT_EQ(sut.save_failure(), unsaved("\ndisk full"));
}

save_failure_case_t const save_failure_cases[] = {
    {"clear", [](session_status_t& status) { status.clear(); }},
    {"info", [](session_status_t& status) { status.show_info("note"); }},
    {"error", [](session_status_t& status) { status.show_error("failure"); }},
    {"configuration_error", [](session_status_t& status) { status.show_configuration_error("invalid"); }},
    {"application", [](session_status_t& status) { status.show_applied({}); }},
    {"configuration_change", [](session_status_t& status) { status.change_configuration(); }},
    {"another_attachment", [](session_status_t& status) { status.change_attachment(true); }},
    {"lost_selection", [](session_status_t& status) { status.change_attachment(false); }},
};
INSTANTIATE_TEST_SUITE_P(operations, session_status_save_failure_test_t, ValuesIn(save_failure_cases),
    test_name_generator_t<save_failure_case_t>{});

//
// replacement
//

struct session_status_replacement_test_t : session_status_test_t
{
    session_status_replacement_test_t() { sut.show_applied(limited); }
};

TEST_F(session_status_replacement_test_t, clear_removes_warning)
{
    sut.clear();
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_replacement_test_t, info_replaces_warning)
{
    sut.show_info("note");
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

TEST_F(session_status_replacement_test_t, error_replaces_warning)
{
    sut.show_error("failure");
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

TEST_F(session_status_replacement_test_t, converged_application_removes_warning)
{
    sut.show_applied(converged);
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

TEST_F(session_status_replacement_test_t, later_warning_replaces_earlier_one)
{
    auto const worse = make_report(outcome_t::children_below_min_width, 0.75);
    sut.show_applied(worse);
    EXPECT_EQ(sut.diagnostic(), quality_report_message(worse));
}

//
// configuration changes
//

struct session_status_configuration_test_t : session_status_test_t
{
    status_message_t const invalid{.text = "invalid", .severity = status_severity_t::error};
};

TEST_F(session_status_configuration_test_t, shows_configuration_error)
{
    sut.show_configuration_error("invalid");
    EXPECT_EQ(sut.message(), invalid);
}

TEST_F(session_status_configuration_test_t, change_clears_configuration_error)
{
    sut.show_configuration_error("invalid");
    sut.change_configuration();
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_configuration_test_t, attachment_change_keeps_configuration_error)
{
    sut.show_configuration_error("invalid");
    sut.change_attachment(true);
    EXPECT_EQ(sut.message(), invalid);
}

TEST_F(session_status_configuration_test_t, change_clears_configuration_error_after_attachment_change)
{
    sut.show_configuration_error("invalid");
    sut.change_attachment(true);
    sut.change_configuration();
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_configuration_test_t, application_replaces_configuration_error)
{
    sut.show_configuration_error("invalid");
    sut.show_applied(converged);
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_configuration_test_t, change_keeps_later_device_error)
{
    sut.show_configuration_error("invalid");
    sut.show_error("failure");
    sut.change_configuration();
    EXPECT_EQ(sut.message(), (status_message_t{.text = "failure", .severity = status_severity_t::error}));
}

TEST_F(session_status_configuration_test_t, change_keeps_information)
{
    sut.show_info("note");
    sut.change_configuration();
    EXPECT_EQ(sut.message(), status_message_t{.text = "note"});
}

TEST_F(session_status_configuration_test_t, change_keeps_quality_of_applied_curve)
{
    sut.show_applied(limited);
    sut.change_configuration();
    EXPECT_EQ(sut.diagnostic(), warning);
}

//
// attachment changes
//

TEST_F(session_status_replacement_test_t, selecting_another_attachment_clears_applied_status)
{
    sut.change_attachment(true);
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_replacement_test_t, losing_selection_drops_warning)
{
    sut.change_attachment(false);
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

TEST_F(session_status_replacement_test_t, losing_selection_keeps_error)
{
    sut.show_error("failure");
    sut.change_attachment(false);
    EXPECT_EQ(sut.message(), (status_message_t{.text = "failure", .severity = status_severity_t::error}));
}

TEST_F(session_status_replacement_test_t, selecting_attachment_clears_error)
{
    sut.show_error("failure");
    sut.change_attachment(true);
    EXPECT_EQ(sut.message(), empty);
}

TEST_F(session_status_replacement_test_t, losing_selection_keeps_information)
{
    sut.show_info("note");
    sut.change_attachment(false);
    EXPECT_EQ(sut.message(), status_message_t{.text = "note"});
}

TEST_F(session_status_replacement_test_t, selecting_attachment_clears_information)
{
    sut.show_info("note");
    sut.change_attachment(true);
    EXPECT_EQ(sut.message(), empty);
}

TEST_F(session_status_replacement_test_t, attachment_change_drops_warning_after_save_failure)
{
    sut.show_save_failure("disk full");
    sut.change_attachment(true);
    EXPECT_EQ(sut.diagnostic(), std::nullopt);
}

} // namespace
} // namespace crv::qt
