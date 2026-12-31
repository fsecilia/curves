// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sampler.hpp"
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/target/curve_target_error.hpp>
#include <crv/target/trace_sampler.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>

namespace crv::ui {
namespace {

struct graph_sampler_test_t : Test
{
    using scalar_t = float_t;
    struct point_t
    {
        scalar_t x;
        scalar_t y;

        auto operator==(point_t const&) const -> bool = default;
    };
    using points_t = std::vector<point_t>;
    using sampler_t = graph_sampler_t<scalar_t, points_t>;
    using range_t = graph_range_t<scalar_t>;
    using failure_t = sampler_t::failure_t;
    using rejection_t = sampler_t::rejection_t;
    using coordinates_t = std::vector<scalar_t>;
    using sample_t = target::trace_sample_t<scalar_t>;
    using sampling_error_t = pipeline::configuration::trace_sampling_error_t<scalar_t>;
    using sampling_result_t = std::expected<std::vector<sample_t>, sampling_error_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(sampling_result_t, sample_traces, (coordinates_t const&), (const));
    };
    StrictMock<mock_target_t> mock_target;

    struct target_t
    {
        mock_target_t* mock;
        scalar_t first = 0;

        auto first_query() const noexcept -> scalar_t { return first; }
        auto domain_end() const noexcept -> scalar_t { return 10; }
        auto sample_traces(std::span<scalar_t const> coordinates) const -> sampling_result_t
        {
            return mock->sample_traces(coordinates_t{coordinates.begin(), coordinates.end()});
        }
    };
    target_t const target{&mock_target};
    sampler_t sampler;

    // sampled at 1.5 and 2.5
    static constexpr auto visible = range_t{.left = 1.75, .width = 1, .sample_count = 1};

    sampling_error_t const evaluation_error{
        .detail = pipeline::configuration::target_evaluation_error_t<scalar_t>{
            .detail = shaping::curve_evaluation_diagnostic_t<scalar_t>{.reason = shaping::curve_evaluation_error_t::nan,
                .operation = shaping::curve_evaluation_operation_t::evaluation,
                .coordinate = 7}}};

    static auto sample(scalar_t gain, scalar_t differential_sensitivity) -> sample_t
    {
        return {
            .gain = gain, .differential_sensitivity = differential_sensitivity, .transfer_elasticity = std::nullopt};
    }

    auto expect_batch() -> void
    {
        EXPECT_CALL(mock_target, sample_traces(coordinates_t{1.5, 2.5}))
            .WillOnce(Return(std::vector{sample(3, 5), sample(7, -2)}));
    }

    auto expect_plot() const -> void
    {
        ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
        auto const& plot = **sampler.result().value();
        EXPECT_THAT(plot.gain_points, ElementsAre(point_t{1.5, 3}, point_t{2.5, 7}));
        EXPECT_THAT(plot.differential_sensitivity_points, ElementsAre(point_t{1.5, 5}, point_t{2.5, -2}));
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

// the strict mock allows only this one call
TEST_F(graph_sampler_test_t, publishes_both_traces_from_one_batch)
{
    expect_batch();
    sampler.update(target, visible);
    expect_plot();
}

TEST_F(graph_sampler_test_t, samples_only_the_assessed_domain)
{
    EXPECT_CALL(mock_target, sample_traces(coordinates_t{0, 7.5, 10}))
        .WillOnce(Return(std::vector{sample(1, 1), sample(2, 2), sample(3, 3)}));
    sampler.update(target_t{.mock = &mock_target, .first = 5}, {.left = -10, .width = 30, .sample_count = 6});
    EXPECT_TRUE(sampler.result() && sampler.result()->has_value());
}

// the strict mock also proves that the target is not sampled
TEST_F(graph_sampler_test_t, range_outside_domain_is_a_successful_empty_plot)
{
    sampler.update(target, {.left = 11, .width = 3, .sample_count = 3});

    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    auto const& plot = **sampler.result().value();
    EXPECT_THAT(plot.gain_points, IsEmpty());
    EXPECT_THAT(plot.differential_sensitivity_points, IsEmpty());
}

TEST_F(graph_sampler_test_t, range_outside_domain_replaces_plot)
{
    expect_batch();
    sampler.update(target, visible);
    sampler.update(target, {.left = 11, .width = 3, .sample_count = 3});

    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    EXPECT_THAT((**sampler.result().value()).gain_points, IsEmpty());
}

TEST_F(graph_sampler_test_t, clearing_a_completed_plot_removes_the_result)
{
    expect_batch();
    sampler.update(target, visible);
    sampler.clear();
    EXPECT_FALSE(sampler.result());
}

//
// failures
//

TEST_F(graph_sampler_test_t, invalid_range_is_rejected_without_sampling)
{
    sampler.update(target, {.left = 0, .width = 3, .sample_count = 0});
    expect_failure({rejection_t{.reason = graph_sample_error_t::invalid_range}});
}

// the detail names the input that failed, and nothing here claims that it was sampled
TEST_F(graph_sampler_test_t, target_failure_is_kept_whole)
{
    EXPECT_CALL(mock_target, sample_traces).WillOnce(Return(std::unexpected{evaluation_error}));
    sampler.update(target, visible);
    expect_failure({evaluation_error});
}

TEST_F(graph_sampler_test_t, failed_replacement_discards_plot_and_allows_retry)
{
    InSequence sequence;
    expect_batch();
    EXPECT_CALL(mock_target, sample_traces).WillOnce(Return(std::unexpected{evaluation_error}));
    expect_batch();

    sampler.update(target, visible);
    sampler.update(target, visible);
    expect_failure({evaluation_error});
    sampler.update(target, visible);
    expect_plot();
}

TEST_F(graph_sampler_test_t, clearing_a_failure_restores_absent_context)
{
    EXPECT_CALL(mock_target, sample_traces).WillOnce(Return(std::unexpected{evaluation_error}));
    sampler.update(target, visible);
    sampler.clear();
    EXPECT_FALSE(sampler.result());
}

TEST_F(graph_sampler_test_t, unrelated_exception_escapes_unchanged_without_old_plot)
{
    InSequence sequence;
    expect_batch();
    EXPECT_CALL(mock_target, sample_traces).WillOnce(Throw(std::runtime_error{"unrelated failure"}));

    sampler.update(target, visible);
    EXPECT_THAT([&] { sampler.update(target, visible); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
    EXPECT_FALSE(sampler.result());
}

struct nonfinite_case_t
{
    char const* name;
    float_t gain;
    float_t differential_sensitivity;
    graph_sample_error_t reason;
};

struct graph_sampler_nonfinite_test_t : graph_sampler_test_t, WithParamInterface<nonfinite_case_t>
{};

TEST_P(graph_sampler_nonfinite_test_t, rejects_whole_plot_at_the_sampled_coordinate)
{
    auto const& [name, gain, differential_sensitivity, reason] = GetParam();
    EXPECT_CALL(mock_target, sample_traces)
        .WillOnce(Return(std::vector{sample(3, 5), sample(gain, differential_sensitivity)}));

    sampler.update(target, visible);

    expect_failure({rejection_t{.reason = reason, .coordinate = 2.5}});
}

constexpr auto nan_value = graph_sampler_test_t::limits_t::quiet_NaN();
constexpr auto inf_value = graph_sampler_test_t::limits_t::infinity();
nonfinite_case_t const nonfinite_cases[] = {
    {"nan_gain", nan_value, 5, graph_sample_error_t::nonfinite_gain},
    {"infinite_gain", inf_value, 5, graph_sample_error_t::nonfinite_gain},
    {"negative_infinite_gain", -inf_value, 5, graph_sample_error_t::nonfinite_gain},
    {"nan_sensitivity", 3, nan_value, graph_sample_error_t::nonfinite_differential_sensitivity},
    {"infinite_sensitivity", 3, inf_value, graph_sample_error_t::nonfinite_differential_sensitivity},
    {"negative_infinite_sensitivity", 3, -inf_value, graph_sample_error_t::nonfinite_differential_sensitivity},
    {"both", nan_value, inf_value, graph_sample_error_t::nonfinite_gain},
};
INSTANTIATE_TEST_SUITE_P(
    cases, graph_sampler_nonfinite_test_t, ValuesIn(nonfinite_cases), test_name_generator_t<nonfinite_case_t>{});

//
// allocation
//

TEST_F(graph_sampler_test_t, retains_point_allocations_through_failure_and_clear)
{
    InSequence sequence;
    expect_batch();
    EXPECT_CALL(mock_target, sample_traces).WillOnce(Return(std::unexpected{evaluation_error}));
    expect_batch();

    sampler.update(target, visible);
    ASSERT_TRUE(sampler.result() && sampler.result()->has_value());
    auto const& plot = **sampler.result().value();
    auto const* const gain_data = plot.gain_points.data();
    auto const* const sensitivity_data = plot.differential_sensitivity_points.data();

    sampler.update(target, visible);
    sampler.clear();
    sampler.update(target, visible);

    expect_plot();
    EXPECT_EQ(plot.gain_points.data(), gain_data);
    EXPECT_EQ(plot.differential_sensitivity_points.data(), sensitivity_data);
}

} // namespace
} // namespace crv::ui
