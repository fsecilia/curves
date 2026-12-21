// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "refinement_report.hpp"
#include <crv/test/test.hpp>
#include <vector>

namespace crv::spline {
namespace {

struct refinement_report_test_t : Test
{
    using scalar_t = float_t;
    using x_t = fixed_t<int_t, 0>;
    using sut_t = refinement_report_t<scalar_t, x_t>;
    using error_t = sut_t::interval_error_t;
    using excess_t = sut_t::tolerance_excess_t;
    using outcome_t = interval_outcome_t;

    static constexpr auto requested_tolerance = scalar_t{0.5};

    struct record_t
    {
        outcome_t outcome;
        error_t error;
    };

    // intervals are two units wide, so neighbors with consecutive even positions touch
    static constexpr auto error_at(int_t left, scalar_t metric_error, scalar_t effective_tolerance = 1.0) -> error_t
    {
        return {.left = x_t{left},
            .right = x_t{left + 2},
            .metric_error = metric_error,
            .effective_tolerance = effective_tolerance};
    }

    static constexpr auto report(auto const&... records) -> sut_t
    {
        auto result = sut_t{.requested_tolerance = requested_tolerance};
        (result.record(records.outcome, records.error), ...);
        return result;
    }
};

TEST_F(refinement_report_test_t, starts_without_intervals)
{
    EXPECT_EQ(report(),
        (sut_t{.requested_tolerance = requested_tolerance,
            .counts = {},
            .max_error = std::nullopt,
            .excess = std::nullopt}));
}

//
// counts
//

struct outcome_case_t
{
    char const* name;
    interval_outcome_t outcome;
    interval_outcome_counts_t expected;
    int_t expected_above_effective_tolerance;
};

struct refinement_report_outcome_test_t : refinement_report_test_t, WithParamInterface<outcome_case_t>
{
    interval_outcome_counts_t const counts = report(record_t{GetParam().outcome, error_at(0, 2.0)}).counts;
};

TEST_P(refinement_report_outcome_test_t, counts_only_its_outcome)
{
    EXPECT_EQ(counts, GetParam().expected);
}

TEST_P(refinement_report_outcome_test_t, adds_one_to_total)
{
    EXPECT_EQ(counts.total(), 1);
}

TEST_P(refinement_report_outcome_test_t, distinguishes_outcomes_above_effective_tolerance)
{
    EXPECT_EQ(counts.above_effective_tolerance(), GetParam().expected_above_effective_tolerance);
}

TEST_P(refinement_report_outcome_test_t, reports_excess_only_above_effective_tolerance)
{
    auto const actual = report(record_t{GetParam().outcome, error_at(0, 2.0)});
    EXPECT_EQ(actual.excess.has_value(), GetParam().expected_above_effective_tolerance != 0);
}

outcome_case_t const outcome_cases[] = {
    {"meets_requested_tolerance", interval_outcome_t::meets_requested_tolerance, {.meets_requested_tolerance = 1}, 0},
    {"meets_effective_tolerance", interval_outcome_t::meets_effective_tolerance, {.meets_effective_tolerance = 1}, 0},
    {"no_interior_midpoint", interval_outcome_t::no_interior_midpoint, {.no_interior_midpoint = 1}, 1},
    {"children_below_min_width", interval_outcome_t::children_below_min_width, {.children_below_min_width = 1}, 1},
    {"segment_budget_exhausted", interval_outcome_t::segment_budget_exhausted, {.segment_budget_exhausted = 1}, 1},
};
INSTANTIATE_TEST_SUITE_P(
    cases, refinement_report_outcome_test_t, ValuesIn(outcome_cases), test_name_generator_t<outcome_case_t>{});

//
// largest error
//

TEST_F(refinement_report_test_t, first_interval_sets_max_error_even_when_exact)
{
    auto const exact = error_at(4, 0.0);
    EXPECT_EQ(report(record_t{outcome_t::meets_requested_tolerance, exact}).max_error, exact);
}

TEST_F(refinement_report_test_t, larger_error_replaces_max_error)
{
    auto const larger = error_at(4, 0.25);
    EXPECT_EQ(report(record_t{outcome_t::meets_requested_tolerance, error_at(0, 0.125)},
                  record_t{outcome_t::meets_requested_tolerance, larger})
                  .max_error,
        larger);
}

TEST_F(refinement_report_test_t, smaller_error_keeps_max_error)
{
    auto const larger = error_at(4, 0.25);
    EXPECT_EQ(report(record_t{outcome_t::meets_requested_tolerance, larger},
                  record_t{outcome_t::meets_requested_tolerance, error_at(0, 0.125)})
                  .max_error,
        larger);
}

TEST_F(refinement_report_test_t, tied_max_error_moves_to_later_left_interval)
{
    auto const leftmost = error_at(0, 0.25, 2.0);
    EXPECT_EQ(report(record_t{outcome_t::meets_requested_tolerance, error_at(4, 0.25)},
                  record_t{outcome_t::meets_requested_tolerance, leftmost})
                  .max_error,
        leftmost);
}

TEST_F(refinement_report_test_t, tied_max_error_keeps_earlier_left_interval)
{
    auto const leftmost = error_at(0, 0.25, 2.0);
    EXPECT_EQ(report(record_t{outcome_t::meets_requested_tolerance, leftmost},
                  record_t{outcome_t::meets_requested_tolerance, error_at(4, 0.25)})
                  .max_error,
        leftmost);
}

//
// excess
//

TEST_F(refinement_report_test_t, single_excess_is_worst_and_spans_its_own_range)
{
    auto const only = error_at(4, 3.0);
    EXPECT_EQ(report(record_t{outcome_t::no_interior_midpoint, only}).excess,
        (excess_t{.worst = only, .left = only.left, .right = only.right}));
}

// The larger error is within a larger allowance, so the worst excess is not the largest error.
TEST_F(refinement_report_test_t, worst_excess_ignores_larger_error_within_its_tolerance)
{
    auto const tolerated = error_at(0, 5.0, 8.0);
    auto const exceeding = error_at(4, 3.0, 1.0);
    auto const actual = report(record_t{outcome_t::meets_effective_tolerance, tolerated},
        record_t{outcome_t::children_below_min_width, exceeding});

    EXPECT_EQ(actual.max_error, tolerated);
    EXPECT_EQ(actual.excess, (excess_t{.worst = exceeding, .left = exceeding.left, .right = exceeding.right}));
}

// The smaller error is many times its tolerance, but the ranking is by error.
TEST_F(refinement_report_test_t, worst_excess_ranks_by_error_rather_than_ratio)
{
    auto const larger_error = error_at(0, 5.0, 4.0);
    auto const larger_ratio = error_at(4, 3.0, 0.0);
    auto const actual = report(record_t{outcome_t::segment_budget_exhausted, larger_error},
        record_t{outcome_t::no_interior_midpoint, larger_ratio});
    ASSERT_TRUE(actual.excess);
    EXPECT_EQ(actual.excess->worst, larger_error);
}

TEST_F(refinement_report_test_t, tied_worst_excess_moves_to_later_left_interval)
{
    auto const leftmost = error_at(0, 3.0, 2.0);
    auto const actual = report(record_t{outcome_t::no_interior_midpoint, error_at(4, 3.0)},
        record_t{outcome_t::segment_budget_exhausted, leftmost});
    ASSERT_TRUE(actual.excess);
    EXPECT_EQ(actual.excess->worst, leftmost);
}

TEST_F(refinement_report_test_t, tied_worst_excess_keeps_earlier_left_interval)
{
    auto const leftmost = error_at(0, 3.0, 2.0);
    auto const actual = report(record_t{outcome_t::segment_budget_exhausted, leftmost},
        record_t{outcome_t::no_interior_midpoint, error_at(4, 3.0)});
    ASSERT_TRUE(actual.excess);
    EXPECT_EQ(actual.excess->worst, leftmost);
}

//
// mixed outcomes
//

struct record_order_case_t
{
    char const* name;
    std::vector<int_t> order;
};

// The outer two intervals meet their tolerances, and so does the one between the excesses. The two largest excesses
// tie, and so do the two largest errors overall.
struct refinement_report_order_test_t : refinement_report_test_t, WithParamInterface<record_order_case_t>
{
    static constexpr record_t records[] = {
        {outcome_t::meets_requested_tolerance, error_at(0, 0.25)},
        {outcome_t::children_below_min_width, error_at(2, 2.0)},
        {outcome_t::no_interior_midpoint, error_at(4, 3.0)},
        {outcome_t::meets_effective_tolerance, error_at(6, 7.0, 8.0)},
        {outcome_t::segment_budget_exhausted, error_at(8, 3.0)},
        {outcome_t::meets_effective_tolerance, error_at(10, 7.0, 9.0)},
    };
};

TEST_P(refinement_report_order_test_t, does_not_depend_on_completion_order)
{
    auto actual = report();
    for (auto const index : GetParam().order) actual.record(records[index].outcome, records[index].error);

    EXPECT_EQ(actual,
        (sut_t{
            .requested_tolerance = requested_tolerance,
            .counts = {.meets_requested_tolerance = 1,
                .meets_effective_tolerance = 2,
                .no_interior_midpoint = 1,
                .children_below_min_width = 1,
                .segment_budget_exhausted = 1},
            .max_error = records[3].error,
            .excess = excess_t{.worst = records[2].error, .left = x_t{2}, .right = x_t{10}},
        }));
}

record_order_case_t const record_order_cases[] = {
    {"left_to_right", {0, 1, 2, 3, 4, 5}},
    {"right_to_left", {5, 4, 3, 2, 1, 0}},
    {"outside_in", {0, 5, 1, 4, 2, 3}},
    {"inside_out", {3, 2, 4, 1, 5, 0}},
};
INSTANTIATE_TEST_SUITE_P(
    orders, refinement_report_order_test_t, ValuesIn(record_order_cases), test_name_generator_t<record_order_case_t>{});

} // namespace
} // namespace crv::spline
