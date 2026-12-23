// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_accuracy_boundary.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace crv::accuracy {
namespace {

struct curve_accuracy_boundary_test_t : Test
{
    using scalar_t = float_t;
    using x_t = fixed_t<int64_t, 52>;
    using reason_t = shaping::curve_evaluation_error_t;
    using diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    static auto evaluation_failure(reason_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason,
            .operation = shaping::curve_evaluation_operation_t::evaluation,
            .coordinate = coordinate,
        };
    }

    struct mock_run_t
    {
        virtual ~mock_run_t() = default;
        MOCK_METHOD(int, call, (), (const));
    };
    StrictMock<mock_run_t> mock_run;

    struct run_t
    {
        mock_run_t* mock;
        auto operator()() const -> int { return mock->call(); }
    };
    run_t const run{&mock_run};
    std::ostringstream diagnostics;
    curve_accuracy_boundary_t<scalar_t, x_t> boundary{diagnostics};
};

TEST_F(curve_accuracy_boundary_test_t, returns_the_operations_success_status)
{
    EXPECT_CALL(mock_run, call()).WillOnce(Return(EXIT_SUCCESS));
    EXPECT_EQ(boundary(run), EXIT_SUCCESS);
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, returns_the_operations_failure_status)
{
    EXPECT_CALL(mock_run, call()).WillOnce(Return(EXIT_FAILURE));
    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_reason_and_full_precision_coordinate)
{
    auto const coordinate = scalar_t{1} / scalar_t{3};
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::unexpected_positive_infinity, coordinate)});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: unexpected_positive_infinity; sample input 0.33333333333333331\n");
}

TEST_F(curve_accuracy_boundary_test_t, reports_quadrature_operation_reason_and_full_precision_bounds)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{quadrature::rule_error_t<scalar_t>{
            .reason = quadrature::rule_error_reason_t::result_not_finite,
            .operation = quadrature::rule_operation_t::average,
            .left = scalar_t{1} / scalar_t{3},
            .right = scalar_t{2},
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: quadrature average result_not_finite; interval [0.33333333333333331, 2]\n");
}

TEST_F(curve_accuracy_boundary_test_t, quadrature_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = quadrature::rule_error_t<float32_t>;
    auto const error = other_diagnostic_t{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::average,
        .left = 1.5f,
        .right = 2.5f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_adaptive_reason_and_full_precision_bounds)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{quadrature::adaptive_error_t<scalar_t>{
            .reason = quadrature::adaptive_error_reason_t::error_sum_not_finite,
            .left = scalar_t{1} / scalar_t{3},
            .right = scalar_t{2},
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: adaptive quadrature error_sum_not_finite; interval [0.33333333333333331, 2]\n");
}

TEST_F(curve_accuracy_boundary_test_t, adaptive_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = quadrature::adaptive_error_t<float32_t>;
    auto const error = other_diagnostic_t{
        .reason = quadrature::adaptive_error_reason_t::error_sum_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_cache_reason_and_full_precision_segment)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{quadrature::antiderivative_cache_error_t<scalar_t>{
            .reason = quadrature::antiderivative_cache_error_reason_t::error_total_not_finite,
            .left = scalar_t{1} / scalar_t{3},
            .right = scalar_t{2},
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: antiderivative cache error_total_not_finite; segment [0.33333333333333331, 2]\n");
}

TEST_F(curve_accuracy_boundary_test_t, cache_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = quadrature::antiderivative_cache_error_t<float32_t>;
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_cache_error_reason_t::error_total_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_antiderivative_operation_reason_and_full_precision_coordinate)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{quadrature::antiderivative_error_t<scalar_t>{
            .reason = quadrature::antiderivative_error_reason_t::prefix_mean_not_finite,
            .operation = quadrature::antiderivative_operation_t::mean,
            .coordinate = scalar_t{1} / scalar_t{3},
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: antiderivative mean prefix_mean_not_finite; input 0.33333333333333331\n");
}

TEST_F(curve_accuracy_boundary_test_t, antiderivative_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = quadrature::antiderivative_error_t<float32_t>;
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_error_reason_t::prefix_mean_not_finite,
        .operation = quadrature::antiderivative_operation_t::mean,
        .coordinate = 2.5f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_curve_target_operation_reason_and_full_precision_coordinate)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{spline::curve_target_error_t<scalar_t>{
            .reason = spline::curve_target_error_reason_t::tangent_not_finite,
            .operation = spline::curve_target_operation_t::transfer_jet,
            .coordinate = scalar_t{1} / scalar_t{3},
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: curve target transfer jet tangent_not_finite; input 0.33333333333333331\n");
}

TEST_F(curve_accuracy_boundary_test_t, curve_target_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = spline::curve_target_error_t<float32_t>;
    auto const error = other_diagnostic_t{
        .reason = spline::curve_target_error_reason_t::tangent_not_finite,
        .operation = spline::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_polynomial_tangent_and_exact_interval)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{spline::segment_polynomial_error_t<scalar_t, x_t>{
            .reason = spline::segment_polynomial_error_reason_t::right_tangent_not_finite,
            .degree = std::nullopt,
            .left = x_t{0},
            .right = to_fixed<x_t>(scalar_t{1} / scalar_t{3}),
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: segment polynomial right_tangent_not_finite; "
        "interval [0 (0), 1501199875790165 (0.33333333333333326)]\n");
}

TEST_F(curve_accuracy_boundary_test_t, reports_polynomial_degree_and_distinguishes_adjacent_endpoints)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{spline::segment_polynomial_error_t<scalar_t, x_t>{
            .reason = spline::segment_polynomial_error_reason_t::local_coefficient_not_finite,
            .degree = 3,
            .left = x_t{2},
            .right = x_t{2} + x_t::literal(1),
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: segment polynomial local_coefficient_not_finite; degree 3; "
        "interval [9007199254740992 (2), 9007199254740993 (2)]\n");
}

TEST_F(curve_accuracy_boundary_test_t, polynomial_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = spline::segment_polynomial_error_t<float32_t, x_t>;
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::normalized_coefficient_not_finite,
        .degree = 2,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, polynomial_failure_in_another_fixed_format_propagates_without_a_report)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::segment_polynomial_error_t<scalar_t, other_x_t>;
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::normalized_coefficient_not_finite,
        .degree = 2,
        .left = other_x_t{1},
        .right = other_x_t{2},
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, reports_residual_value_sample_and_distinguishes_adjacent_coordinates)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{spline::residual_error_t<scalar_t, x_t>{
            .reason = spline::residual_error_reason_t::metric_error_invalid,
            .left = x_t{2},
            .right = x_t{2} + x_t::literal(1),
            .sample = x_t{2} + x_t::literal(1),
            .value = std::numeric_limits<scalar_t>::infinity(),
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: residual metric_error_invalid; value inf; sample 9007199254740993 (2); "
        "interval [9007199254740992 (2), 9007199254740993 (2)]\n");
}

TEST_F(curve_accuracy_boundary_test_t, reports_residual_without_sample_at_full_precision)
{
    EXPECT_CALL(mock_run, call())
        .WillOnce(throw_diagnostic_t{spline::residual_error_t<scalar_t, x_t>{
            .reason = spline::residual_error_reason_t::standard_node_invalid,
            .left = x_t{0},
            .right = to_fixed<x_t>(scalar_t{1} / scalar_t{3}),
            .sample = std::nullopt,
            .value = scalar_t{1} / scalar_t{3} - 1,
        }});

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: residual standard_node_invalid; value -0.66666666666666674; "
        "interval [0 (0), 1501199875790165 (0.33333333333333326)]\n");
}

TEST_F(curve_accuracy_boundary_test_t, residual_failure_in_another_precision_propagates_without_a_report)
{
    using other_diagnostic_t = spline::residual_error_t<float32_t, x_t>;
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::weight_invalid,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1},
        .value = -1.0f,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, residual_failure_in_another_fixed_format_propagates_without_a_report)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::residual_error_t<scalar_t, other_x_t>;
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::weight_invalid,
        .left = other_x_t{1},
        .right = other_x_t{2},
        .sample = other_x_t{1},
        .value = -1.0,
    };
    EXPECT_CALL(mock_run, call()).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { boundary(run); }, throws_diagnostic<other_diagnostic_t>(error));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, unrelated_runtime_error_propagates_without_a_report)
{
    EXPECT_CALL(mock_run, call()).WillOnce(Throw(std::runtime_error{"unrelated failure"}));

    EXPECT_THAT([&] { boundary(run); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, explicit_spline_failure_remains_distinct)
{
    using fixed_t = crv::fixed_t<int64_t, 16>;
    using construction_reason_t = spline::spline_construction_error_reason_t;
    auto const error = spline::spline_construction_error_t<fixed_t>{
        construction_reason_t::minimum_interval_width, fixed_t{1}, fixed_t{2}};

    EXPECT_EQ(report_construction_failure(diagnostics, error), EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Spline construction failed: minimum_interval_width; interval [65536 (1), 131072 (2)]\n");
}

TEST_F(curve_accuracy_boundary_test_t, reports_rejected_seed_partition_coordinates)
{
    using fixed_t = crv::fixed_t<int64_t, 16>;
    using construction_reason_t = spline::spline_construction_error_reason_t;
    auto const error = spline::spline_construction_error_t<fixed_t>{
        construction_reason_t::invalid_seed_partition, fixed_t{2}, fixed_t{1}};

    EXPECT_EQ(report_construction_failure(diagnostics, error), EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Spline construction failed: invalid_seed_partition; interval [131072 (2), 65536 (1)]\n");
}

struct refinement_accuracy_report_test_t : curve_accuracy_boundary_test_t
{
    using x_t = crv::fixed_t<int64_t, 16>;
    using report_t = spline::refinement_report_t<scalar_t, x_t>;
    using outcome_t = spline::interval_outcome_t;

    report_t report{.requested_tolerance = 0.25};

    auto record(outcome_t outcome, int_t left, scalar_t metric_error, scalar_t effective_tolerance) -> void
    {
        report.record(outcome,
            {.left = x_t{left},
                .right = x_t{left + 1},
                .metric_error = metric_error,
                .effective_tolerance = effective_tolerance});
    }
};

TEST_F(refinement_accuracy_report_test_t, describes_converged_refinement_without_warning)
{
    record(outcome_t::meets_requested_tolerance, 0, scalar_t{1} / scalar_t{8}, 0.25);

    report_refinement(diagnostics, report);

    EXPECT_EQ(diagnostics.str(),
        "Spline refinement: requested tolerance 0.25; segments 1; meets_requested_tolerance 1; "
        "meets_effective_tolerance 0; no_interior_midpoint 0; children_below_min_width 0; segment_budget_exhausted 0\n"
        "Largest sampled gain error: 0.125; effective tolerance 0.25; interval [0 (0), 65536 (1)]\n");
}

// the largest error is within its own allowance, so the warning names a different interval
TEST_F(refinement_accuracy_report_test_t, warns_about_intervals_above_effective_tolerance)
{
    record(outcome_t::meets_effective_tolerance, 0, 0.75, 1.0);
    record(outcome_t::no_interior_midpoint, 1, 0.5, 0.25);
    record(outcome_t::children_below_min_width, 2, 0.375, 0.25);
    record(outcome_t::segment_budget_exhausted, 3, 0.375, 0.25);

    report_refinement(diagnostics, report);

    EXPECT_EQ(diagnostics.str(),
        "Spline refinement: requested tolerance 0.25; segments 4; meets_requested_tolerance 0; "
        "meets_effective_tolerance 1; no_interior_midpoint 1; children_below_min_width 1; segment_budget_exhausted 1\n"
        "Largest sampled gain error: 0.75; effective tolerance 1; interval [0 (0), 65536 (1)]\n"
        "Warning: 3 segments exceed their effective tolerance; enclosing range [65536 (1), 262144 (4)]; "
        "largest sampled gain error among them: 0.5; effective tolerance 0.25; interval [65536 (1), 131072 (2)]\n");
}

TEST_F(refinement_accuracy_report_test_t, restores_stream_precision)
{
    auto const precision = diagnostics.precision();
    report_refinement(diagnostics, report);
    EXPECT_EQ(diagnostics.precision(), precision);
}

struct spline_error_name_case_t
{
    spline::spline_construction_error_reason_t reason;
    char const* name;
};

struct spline_error_name_test_t : TestWithParam<spline_error_name_case_t>
{};

TEST_P(spline_error_name_test_t, names_reason)
{
    EXPECT_EQ(error_name(GetParam().reason), GetParam().name);
}

spline_error_name_case_t const spline_error_name_cases[] = {
    {spline::spline_construction_error_reason_t::invalid_seed_partition, "invalid_seed_partition"},
    {spline::spline_construction_error_reason_t::segment_budget_exhausted, "segment_budget_exhausted"},
    {spline::spline_construction_error_reason_t::minimum_interval_width, "minimum_interval_width"},
    {spline::spline_construction_error_reason_t::gain_anchor_not_representable, "gain_anchor_not_representable"},
    {spline::spline_construction_error_reason_t::segment_not_representable, "segment_not_representable"},
    {spline::spline_construction_error_reason_t::locator_not_representable, "locator_not_representable"},
    {spline::spline_construction_error_reason_t::tangent_not_representable, "tangent_not_representable"},
    {spline::spline_construction_error_reason_t::final_gain_decreasing, "final_gain_decreasing"},
};
INSTANTIATE_TEST_SUITE_P(reasons, spline_error_name_test_t, ValuesIn(spline_error_name_cases),
    test_name_generator_t<spline_error_name_case_t>{});

} // namespace
} // namespace crv::accuracy
