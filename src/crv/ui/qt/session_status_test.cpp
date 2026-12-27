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
    QString const warning = quality_report_message(limited).value().text;

    static constexpr auto saved_text = "Configuration applied and saved.";
    static constexpr auto unsaved_text = "Live configuration was applied, but saving the authored settings failed.";

    session_status_t sut;
};

TEST_F(session_status_test_t, starts_empty)
{
    EXPECT_EQ(sut.text(), "");
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_test_t, shows_info)
{
    sut.show_info("note");
    EXPECT_EQ(sut.text(), "note");
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_test_t, shows_error)
{
    sut.show_error("failure");
    EXPECT_EQ(sut.text(), "failure");
    EXPECT_EQ(sut.severity(), status_severity_t::error);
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

TEST_F(session_status_test_t, limited_application_warns_before_saving)
{
    sut.show_applied(limited);
    EXPECT_EQ(sut.text(), warning);
    EXPECT_EQ(sut.severity(), status_severity_t::warning);
}

//
// saving
//

TEST_F(session_status_test_t, saving_converged_application_is_ordinary_success)
{
    sut.show_applied(converged);
    sut.show_saved();
    EXPECT_EQ(sut.text(), saved_text);
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_test_t, information_survives_saving_without_becoming_a_warning)
{
    sut.show_applied(effective);
    sut.show_saved();
    EXPECT_EQ(sut.text(), saved_text + ("\n\n" + quality_report_message(effective).value().text));
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_test_t, warning_survives_saving)
{
    sut.show_applied(limited);
    sut.show_saved();
    EXPECT_EQ(sut.text(), saved_text + ("\n\n" + warning));
    EXPECT_EQ(sut.severity(), status_severity_t::warning);
}

TEST_F(session_status_test_t, warning_survives_save_failure)
{
    sut.show_applied(limited);
    sut.show_save_failure("disk full");
    EXPECT_EQ(sut.text(), unsaved_text + ("\ndisk full\n\n" + warning));
    EXPECT_EQ(sut.severity(), status_severity_t::error);
}

TEST_F(session_status_test_t, save_failure_without_detail_has_no_blank_line)
{
    sut.show_applied(converged);
    sut.show_save_failure({});
    EXPECT_EQ(sut.text(), unsaved_text);
    EXPECT_EQ(sut.severity(), status_severity_t::error);
}

//
// replacement
//

struct session_status_replacement_test_t : session_status_test_t
{
    session_status_replacement_test_t()
    {
        sut.show_applied(limited);
        sut.show_saved();
    }
};

TEST_F(session_status_replacement_test_t, clear_removes_warning)
{
    sut.clear();
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_replacement_test_t, info_replaces_warning)
{
    sut.show_info("note");
    EXPECT_EQ(sut.text(), "note");
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_replacement_test_t, error_replaces_warning)
{
    sut.show_error("failure");
    EXPECT_EQ(sut.text(), "failure");
}

TEST_F(session_status_replacement_test_t, converged_application_removes_warning)
{
    sut.show_applied(converged);
    sut.show_saved();
    EXPECT_EQ(sut.text(), saved_text);
}

TEST_F(session_status_replacement_test_t, later_warning_replaces_earlier_one)
{
    auto const worse = make_report(outcome_t::children_below_min_width, 0.75);
    sut.show_applied(worse);
    EXPECT_EQ(sut.text(), quality_report_message(worse).value().text);
}

//
// attachment changes
//

TEST_F(session_status_replacement_test_t, selecting_another_attachment_clears_applied_status)
{
    sut.change_attachment(true);
    EXPECT_EQ(sut, session_status_t{});
}

TEST_F(session_status_replacement_test_t, losing_selection_drops_only_warning)
{
    sut.change_attachment(false);
    EXPECT_EQ(sut.text(), saved_text);
    EXPECT_EQ(sut.severity(), status_severity_t::info);
}

TEST_F(session_status_replacement_test_t, attachment_change_keeps_save_failure_without_warning)
{
    sut.show_save_failure("disk full");
    sut.change_attachment(true);
    EXPECT_EQ(sut.text(), unsaved_text + QString{"\ndisk full"});
    EXPECT_EQ(sut.severity(), status_severity_t::error);
}

} // namespace
} // namespace crv::qt
