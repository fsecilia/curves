// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "quality_report_message.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <string>

namespace crv::qt {
namespace {

struct quality_report_message_test_t : Test
{
    using report_t = pipeline::configuration::compiler_t::quality_report_t;
    using spline_report_t = report_t::spline_report_t;
    using error_t = spline_report_t::interval_error_t;
    using x_t = spline_report_t::x_t;
    using outcome_t = spline::interval_outcome_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    report_t report{.spline = {.requested_tolerance = 0.25}};

    // records a segment two units wide
    auto record(outcome_t outcome, int_t left, report_t::scalar_t metric_error,
        report_t::scalar_t effective_tolerance = 0.25) -> void
    {
        report.spline.record(outcome,
            error_t{.left = x_t{left},
                .right = x_t{left + 2},
                .metric_error = metric_error,
                .effective_tolerance = effective_tolerance});
    }

    auto text() const -> std::string { return quality_report_message(report).value().text.toStdString(); }
};

TEST_F(quality_report_message_test_t, requested_tolerance_has_no_message)
{
    record(outcome_t::meets_requested_tolerance, 0, 0.25);
    EXPECT_EQ(quality_report_message(report), std::nullopt);
}

//
// effective tolerance
//

struct quality_report_effective_message_test_t : quality_report_message_test_t
{
    quality_report_effective_message_test_t()
    {
        record(outcome_t::meets_requested_tolerance, 0, 0.125);
        record(outcome_t::meets_effective_tolerance, 2, 0.5, 0.75);
        record(outcome_t::meets_effective_tolerance, 4, 0.375, 0.5);
    }
};

TEST_F(quality_report_effective_message_test_t, is_information)
{
    EXPECT_EQ(quality_report_message(report).value().severity, status_severity_t::info);
}

TEST_F(quality_report_effective_message_test_t, describes_count_error_and_both_tolerances)
{
    EXPECT_EQ(text(),
        "Part of the applied curve meets its tolerance only after allowing for rounding noise.\n"
        "Affected segments: 2 of 3.\n"
        "Largest sampled gain error: 0.5 (requested tolerance 0.25, 0.75 with the allowance).\n"
        "Its segment covers velocities 2 to 4.");
}

//
// excess
//

struct quality_report_excess_message_test_t : quality_report_message_test_t
{
    quality_report_excess_message_test_t()
    {
        record(outcome_t::meets_requested_tolerance, 0, 0.125);
        record(outcome_t::children_below_min_width, 2, 0.5);
        record(outcome_t::meets_requested_tolerance, 4, 0.125);
        record(outcome_t::segment_budget_exhausted, 6, 0.625, 0.375);
    }
};

TEST_F(quality_report_excess_message_test_t, is_warning)
{
    EXPECT_EQ(quality_report_message(report).value().severity, status_severity_t::warning);
}

TEST_F(quality_report_excess_message_test_t, describes_count_reasons_range_and_error)
{
    EXPECT_EQ(text(),
        "Warning: part of the applied curve exceeds its approximation tolerance.\n"
        "Affected segments: 2 of 4 (segment budget exhausted: 1, minimum segment width reached: 1).\n"
        "Affected velocities: within 2 to 8. Other segments in this range may meet the tolerance.\n"
        "Largest sampled gain error in an affected segment: 0.625 (tolerance 0.375).");
}

// this segment's larger error is within its own larger allowance, so it is not the error to report
TEST_F(quality_report_excess_message_test_t, pairs_error_with_the_tolerance_it_exceeds)
{
    record(outcome_t::meets_effective_tolerance, 8, 0.875, 1.0);
    EXPECT_THAT(text(), EndsWith("Largest sampled gain error in an affected segment: 0.625 (tolerance 0.375)."));
}

TEST_F(quality_report_message_test_t, single_affected_segment_shares_its_range_with_no_other)
{
    record(outcome_t::children_below_min_width, 2, 0.5);
    EXPECT_THAT(text(), Not(HasSubstr("Other segments")));
}

// The endpoints are neighboring fixed values that round to the same scalar.
struct quality_report_narrow_segment_test_t : quality_report_message_test_t
{
    auto record_narrow(outcome_t outcome) -> void
    {
        report.spline.record(outcome,
            error_t{
                .left = x_t{2}, .right = x_t{2} + x_t::literal(1), .metric_error = 0.5, .effective_tolerance = 0.375});
    }
};

TEST_F(quality_report_narrow_segment_test_t, excess_is_near_one_velocity)
{
    record_narrow(outcome_t::no_interior_midpoint);
    EXPECT_THAT(text(), HasSubstr("\nAffected velocities: near 2.\n"));
}

TEST_F(quality_report_narrow_segment_test_t, effective_error_is_near_one_velocity)
{
    record_narrow(outcome_t::meets_effective_tolerance);
    EXPECT_THAT(text(), EndsWith("\nIts segment is near velocity 2."));
}

//
// integration
//

struct quality_report_integration_message_test_t : quality_report_message_test_t
{
    static constexpr auto expected = "Warning: the sensitivity curve could not be integrated accurately enough.\n"
                                     "Largest estimated gain error: 0.5, near velocity 3 (tolerance 0.25).";

    auto author_error(report_t::scalar_t error) -> void
    {
        report.integration_error = report_t::integration_error_t{.error = error, .coordinate = 3.0};
    }
};

TEST_F(quality_report_integration_message_test_t, error_within_tolerance_has_no_message)
{
    author_error(0.25);
    EXPECT_EQ(quality_report_message(report), std::nullopt);
}

TEST_F(quality_report_integration_message_test_t, excess_is_warning)
{
    author_error(0.5);
    EXPECT_EQ(quality_report_message(report).value().severity, status_severity_t::warning);
}

TEST_F(quality_report_integration_message_test_t, excess_describes_error_and_location)
{
    author_error(0.5);
    EXPECT_EQ(text(), expected);
}

// the spline's own message is only information here, but the integration still needs a warning
TEST_F(quality_report_integration_message_test_t, excess_precedes_spline_message)
{
    record(outcome_t::meets_effective_tolerance, 2, 0.5, 0.75);
    auto const spline_text = text();

    author_error(0.5);

    EXPECT_EQ(text(), std::string{expected} + "\n\n" + spline_text);
}

TEST_F(quality_report_integration_message_test_t, excess_raises_severity_of_spline_message)
{
    record(outcome_t::meets_effective_tolerance, 2, 0.5, 0.75);
    author_error(0.5);
    EXPECT_EQ(quality_report_message(report).value().severity, status_severity_t::warning);
}

struct limiting_reason_case_t
{
    char const* name;
    spline::interval_outcome_t outcome;
    char const* message;
};

struct quality_report_reason_test_t : quality_report_message_test_t, WithParamInterface<limiting_reason_case_t>
{};

TEST_P(quality_report_reason_test_t, names_only_the_reason_that_applies)
{
    record(GetParam().outcome, 2, 0.5);
    EXPECT_THAT(text(), HasSubstr(GetParam().message));
}

limiting_reason_case_t const limiting_reason_cases[] = {
    {"segment_budget_exhausted", spline::interval_outcome_t::segment_budget_exhausted,
        "Affected segments: 1 of 1 (segment budget exhausted: 1)."},
    {"children_below_min_width", spline::interval_outcome_t::children_below_min_width,
        "Affected segments: 1 of 1 (minimum segment width reached: 1)."},
    {"no_interior_midpoint", spline::interval_outcome_t::no_interior_midpoint,
        "Affected segments: 1 of 1 (segment cannot be divided: 1)."},
};
INSTANTIATE_TEST_SUITE_P(reasons, quality_report_reason_test_t, ValuesIn(limiting_reason_cases),
    test_name_generator_t<limiting_reason_case_t>{});

} // namespace
} // namespace crv::qt
