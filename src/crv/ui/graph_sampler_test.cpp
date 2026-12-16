// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sampler.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <stdexcept>
#include <vector>

namespace crv::ui {
namespace {

struct graph_sampler_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    struct point_t
    {
        scalar_t x;
        scalar_t y;

        auto operator==(point_t const&) const -> bool = default;
    };
    using points_t = std::vector<point_t>;
    using sampler_t = graph_sampler_t<scalar_t, points_t>;
    using failure_t = sampler_t::failure_t;
    using evaluation_error_t = shaping::curve_evaluation_error_t;
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    static constexpr auto nan_value = limits_t::quiet_NaN();
    static constexpr auto inf_value = limits_t::infinity();

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(jet_t, evaluate, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        mock_curve_t* mock;
        auto operator()(jet_t input) const -> jet_t { return mock->evaluate(input); }
    };
    curve_t const curve{&mock_curve};
    sampler_t sampler;

    struct foreign_error_t
    {
        int_t value;
    };

    static auto evaluation_failure(evaluation_error_t reason, scalar_t coordinate) -> evaluation_diagnostic_t
    {
        return {
            .reason = reason,
            .operation = shaping::curve_evaluation_operation_t::evaluation,
            .coordinate = coordinate,
        };
    }

    auto expect_plot() -> void
    {
        InSequence sequence;
        EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
        EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Return(jet_t{7.0, -2.0}));
        EXPECT_CALL(mock_curve, evaluate(jet_t(2.5, 1.0))).WillOnce(Return(jet_t{11.0, 13.0}));
    }

    auto expect_failure(failure_t const& expected) const -> void
    {
        ASSERT_TRUE(sampler.result());
        ASSERT_FALSE(sampler.result()->has_value());
        EXPECT_EQ(sampler.result()->error(), expected);
    }
};

TEST_F(graph_sampler_test_t, starts_without_a_sampling_result)
{
    EXPECT_FALSE(sampler.result());
}

TEST_F(graph_sampler_test_t, publishes_all_half_step_samples_with_unit_tangent)
{
    expect_plot();
    sampler.update(curve, 0.0, 3.0, 3);

    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    EXPECT_THAT(plot.function_points, ElementsAre(point_t{0.5, 3.0}, point_t{1.5, 7.0}, point_t{2.5, 11.0}));
    EXPECT_THAT(plot.derivative_points, ElementsAre(point_t{0.5, 5.0}, point_t{1.5, -2.0}, point_t{2.5, 13.0}));
}

TEST_F(graph_sampler_test_t, retains_both_point_allocations_when_resampling_within_capacity)
{
    InSequence sequence;
    expect_plot();
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Return(jet_t{23.0, 29.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(4.5, 1.0))).WillOnce(Return(jet_t{31.0, 37.0}));
    expect_plot();

    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    auto const* function_data = plot.function_points.data();
    auto const* derivative_data = plot.derivative_points.data();

    sampler.update(curve, 0.0, 6.0, 2);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.data(), function_data);
    EXPECT_EQ(sampler.result()->value()->derivative_points.data(), derivative_data);
    EXPECT_THAT(sampler.result()->value()->function_points, ElementsAre(point_t{1.5, 23.0}, point_t{4.5, 31.0}));
    EXPECT_THAT(sampler.result()->value()->derivative_points, ElementsAre(point_t{1.5, 29.0}, point_t{4.5, 37.0}));

    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.data(), function_data);
    EXPECT_EQ(sampler.result()->value()->derivative_points.data(), derivative_data);
}

TEST_F(graph_sampler_test_t, preserves_lattice_when_panned_to_positive_input)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(2.5, 1.0))).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(3.5, 1.0))).WillOnce(Return(jet_t{13.0, 17.0}));
    sampler.update(curve, 2.0, 2.0, 2);

    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    EXPECT_THAT(plot.function_points, ElementsAre(point_t{1.5, 3.0}, point_t{2.5, 7.0}, point_t{3.5, 13.0}));
    EXPECT_THAT(plot.derivative_points, ElementsAre(point_t{1.5, 5.0}, point_t{2.5, 11.0}, point_t{3.5, 17.0}));
}

TEST_F(graph_sampler_test_t, excludes_negative_input_when_panned_across_origin)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
    sampler.update(curve, -2.0, 3.0, 3);

    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    EXPECT_THAT(plot.function_points, ElementsAre(point_t{0.5, 3.0}));
    EXPECT_THAT(plot.derivative_points, ElementsAre(point_t{0.5, 5.0}));
}

TEST_F(graph_sampler_test_t, entirely_negative_domain_is_a_successful_empty_plot)
{
    sampler.update(curve, -5.0, 3.0, 3);

    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    EXPECT_THAT(plot.function_points, IsEmpty());
    EXPECT_THAT(plot.derivative_points, IsEmpty());
}

TEST_F(graph_sampler_test_t, clearing_a_completed_plot_removes_the_result)
{
    expect_plot();
    sampler.update(curve, 0.0, 3.0, 3);
    sampler.clear();
    EXPECT_FALSE(sampler.result());
}

TEST_F(graph_sampler_test_t, evaluation_exception_on_first_sample_preserves_reason_and_coordinate)
{
    auto const reason = evaluation_error_t::negative_finite_result;
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(throw_diagnostic_t{evaluation_failure(reason, 0.5)});
    sampler.update(curve, 0.0, 3.0, 3);
    expect_failure({reason, 0.5});
}

TEST_F(graph_sampler_test_t, failed_replacement_discards_old_and_partial_plot_and_allows_retry)
{
    InSequence sequence;
    expect_plot();
    auto const reason = evaluation_error_t::nonfinite_derivative;
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{17.0, 19.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(throw_diagnostic_t{evaluation_failure(reason, 1.5)});
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Return(jet_t{23.0, 29.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(4.5, 1.0))).WillOnce(Return(jet_t{31.0, 37.0}));

    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    sampler.update(curve, 0.0, 3.0, 3);
    expect_failure({reason, 1.5});

    sampler.update(curve, 0.0, 6.0, 2);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    EXPECT_THAT(plot.function_points, ElementsAre(point_t{1.5, 23.0}, point_t{4.5, 31.0}));
    EXPECT_THAT(plot.derivative_points, ElementsAre(point_t{1.5, 29.0}, point_t{4.5, 37.0}));
}

// a shaped curve can reject a nested coordinate that differs from the sample the user sees
TEST_F(graph_sampler_test_t, evaluation_exception_reports_sample_rather_than_nested_coordinate)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0)))
        .WillOnce(throw_diagnostic_t{evaluation_failure(evaluation_error_t::nan, 7.0)});
    sampler.update(curve, 0.0, 3.0, 3);
    expect_failure({evaluation_error_t::nan, 0.5});
}

TEST_F(graph_sampler_test_t, retains_point_allocations_through_failure_and_clear)
{
    InSequence sequence;
    expect_plot();
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0)))
        .WillOnce(throw_diagnostic_t{evaluation_failure(evaluation_error_t::nan, 1.5)});
    expect_plot();
    expect_plot();

    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    auto const* function_data = sampler.result()->value()->function_points.data();
    auto const* derivative_data = sampler.result()->value()->derivative_points.data();

    sampler.update(curve, 0.0, 3.0, 3);
    expect_failure({evaluation_error_t::nan, 1.5});
    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.data(), function_data);
    EXPECT_EQ(sampler.result()->value()->derivative_points.data(), derivative_data);

    sampler.clear();
    ASSERT_FALSE(sampler.result());
    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.data(), function_data);
    EXPECT_EQ(sampler.result()->value()->derivative_points.data(), derivative_data);
}

struct nonfinite_case_t
{
    char const* name;
    graph_sampler_test_t::jet_t output;
    graph_sample_error_t reason;
};

nonfinite_case_t const nonfinite_cases[] = {
    {"nan_primal", {graph_sampler_test_t::nan_value, 5.0}, graph_sample_error_t::nonfinite_primal},
    {"infinite_primal", {graph_sampler_test_t::inf_value, 5.0}, graph_sample_error_t::nonfinite_primal},
    {"negative_infinite_primal", {-graph_sampler_test_t::inf_value, 5.0}, graph_sample_error_t::nonfinite_primal},
    {"nan_tangent", {3.0, graph_sampler_test_t::nan_value}, graph_sample_error_t::nonfinite_tangent},
    {"infinite_tangent", {3.0, graph_sampler_test_t::inf_value}, graph_sample_error_t::nonfinite_tangent},
    {"negative_infinite_tangent", {3.0, -graph_sampler_test_t::inf_value}, graph_sample_error_t::nonfinite_tangent},
    {"both_nonfinite", {graph_sampler_test_t::nan_value, graph_sampler_test_t::inf_value},
        graph_sample_error_t::nonfinite_primal},
};

struct graph_sampler_nonfinite_test_t : graph_sampler_test_t, WithParamInterface<nonfinite_case_t>
{};

TEST_P(graph_sampler_nonfinite_test_t, rejects_returned_nonfinite_sample_without_claiming_evaluator_throw)
{
    InSequence sequence;
    expect_plot();
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Return(GetParam().output));

    sampler.update(curve, 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    sampler.update(curve, 0.0, 3.0, 3);
    expect_failure({GetParam().reason, 1.5});
}

INSTANTIATE_TEST_SUITE_P(
    cases, graph_sampler_nonfinite_test_t, ValuesIn(nonfinite_cases), test_name_generator_t<nonfinite_case_t>{});

TEST_F(graph_sampler_test_t, clearing_a_failure_restores_absent_context)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0)))
        .WillOnce(throw_diagnostic_t{evaluation_failure(evaluation_error_t::nan, 0.5)});
    sampler.update(curve, 0.0, 3.0, 3);
    sampler.clear();
    EXPECT_FALSE(sampler.result());
}

TEST_F(graph_sampler_test_t, unrelated_exception_escapes_unchanged_without_old_plot)
{
    InSequence sequence;
    expect_plot();
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Return(jet_t{3.0, 5.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t(1.5, 1.0))).WillOnce(Throw(foreign_error_t{19}));
    sampler.update(curve, 0.0, 3.0, 3);
    try
    {
        sampler.update(curve, 0.0, 3.0, 3);
        FAIL() << "expected foreign_error_t";
    }
    catch (foreign_error_t const& error)
    {
        EXPECT_EQ(error.value, 19);
    }
    EXPECT_FALSE(sampler.result());
}

TEST_F(graph_sampler_test_t, unrelated_runtime_error_is_not_an_evaluation_failure)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t(0.5, 1.0))).WillOnce(Throw(std::runtime_error{"unrelated failure"}));
    EXPECT_THAT([&] { sampler.update(curve, 0.0, 3.0, 3); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
    EXPECT_FALSE(sampler.result());
}

struct invalid_range_case_t
{
    char const* name;
    graph_sampler_test_t::scalar_t left;
    graph_sampler_test_t::scalar_t width;
    int_t count;
};

invalid_range_case_t const invalid_range_cases[] = {
    {"zero_count", 0.0, 3.0, 0},
    {"negative_count", 0.0, 3.0, -1},
    {"zero_width", 0.0, 0.0, 3},
    {"negative_width", 0.0, -3.0, 3},
    {"nonfinite_left", graph_sampler_test_t::nan_value, 3.0, 3},
    {"nonfinite_width", 0.0, graph_sampler_test_t::inf_value, 3},
    {"underflowed_step", 0.0, graph_sampler_test_t::limits_t::denorm_min(), 3},
    {"underflowed_half_step", 0.0, graph_sampler_test_t::limits_t::denorm_min(), 1},
    {"unrepresentable_index", graph_sampler_test_t::limits_t::max(), 3.0, 3},
    {"overflowed_right", graph_sampler_test_t::limits_t::max(), graph_sampler_test_t::limits_t::max(), 3},
};

struct graph_sampler_invalid_range_test_t : graph_sampler_test_t, WithParamInterface<invalid_range_case_t>
{};

TEST_P(graph_sampler_invalid_range_test_t, invalid_sampling_range_is_not_an_evaluation_failure)
{
    auto const& request = GetParam();
    sampler.update(curve, request.left, request.width, request.count);
    expect_failure({graph_sample_error_t::invalid_range, std::nullopt});
}

INSTANTIATE_TEST_SUITE_P(cases, graph_sampler_invalid_range_test_t, ValuesIn(invalid_range_cases),
    test_name_generator_t<invalid_range_case_t>{});

} // namespace
} // namespace crv::ui
