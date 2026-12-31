// SPDX-License-Identifier: MIT

/// \file
/// \brief graphs production targets, and compares the traces with the targets that the compiler would fit
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sampler.hpp"
#include <crv/curves/curve_interpretation.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/test/test.hpp>
#include <crv/tuple.hpp>
#include <gmock/gmock.h>
#include <ranges>
#include <stdexcept>
#include <tuple>

namespace crv::ui {
namespace {

struct graph_sampler_integration_test_t : Test
{
    using composition_t = pipeline::configuration::retained_target_composition_t;
    using target_composition_t = pipeline::configuration::target_composition_t;
    using scalar_t = composition_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using interpretation_t = curves::curve_interpretation_t;

    struct point_t
    {
        scalar_t x;
        scalar_t y;

        auto operator==(point_t const&) const -> bool = default;
    };
    using points_t = std::vector<point_t>;
    using sampler_t = graph_sampler_t<scalar_t, points_t>;
    using plot_t = sampler_t::plot_t;
    using range_t = graph_range_t<scalar_t>;

    static constexpr auto domain_end = target_composition_t::domain_end;
    static constexpr auto whole_domain = range_t{.left = -10, .width = domain_end + 20, .sample_count = 200};

    static auto visit_active(model::curves_t& curves, auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    static auto author(model::curve_id_t id, interpretation_t interpretation) -> model::curves_t
    {
        auto curves = model::curves_t{};
        curves.active.value(id);
        visit_active(curves, [&](auto& config) { config.interpretation.value(interpretation); });
        return curves;
    }

    static auto sample(model::curves_t const& curves, range_t const& range) -> plot_t
    {
        auto sampler = sampler_t{};
        sampler.update(*composition_t::create_builder()(curves).value(), range);
        return *sampler.result().value().value();
    }

    // Evaluates a target that was built separately, at the coordinates of a plot. This does not go through the retained
    // target or its sampler. It takes the sensitivity from the transfer that the spline is fitted to.
    static auto evaluate(model::curves_t const& curves, points_t const& points) -> plot_t
    {
        return target_composition_t::create_builder()(
            curves, domain_end,
            [&](auto const& interpreted) -> plot_t {
                auto result = plot_t{};
                for (auto const& [x, _] : points)
                {
                    auto const transfer = interpreted.target.transfer(jet_t{x, scalar_t{1}});
                    result.gain_points.push_back({x, interpreted.target.gain(x)});
                    result.differential_sensitivity_points.push_back({x, tangent(transfer)});
                }
                return result;
            },
            [](auto const&) -> plot_t { throw std::runtime_error{"authored curve has no target"}; });
    }
};

//
// registered curves
//

struct graph_sampler_registered_curve_test_t
    : graph_sampler_integration_test_t,
      WithParamInterface<std::tuple<model::curve_id_t, curves::curve_interpretation_t>>
{
    model::curves_t curves = author(std::get<0>(GetParam()), std::get<1>(GetParam()));

    auto expect_agreement() const -> void
    {
        auto const plot = sample(curves, whole_domain);
        auto const expected = evaluate(curves, plot.gain_points);

        ASSERT_FALSE(plot.gain_points.empty());
        EXPECT_EQ(plot.gain_points, expected.gain_points);
        EXPECT_EQ(plot.differential_sensitivity_points, expected.differential_sensitivity_points);
    }
};

TEST_P(graph_sampler_registered_curve_test_t, traces_agree_with_production_target)
{
    expect_agreement();
}

TEST_P(graph_sampler_registered_curve_test_t, traces_of_shaped_curve_agree_with_production_target)
{
    visit_active(curves, [](auto& config) {
        config.common.scale.output.value(3.0);
        config.common.anchor.mode.value(model::anchor_mode_t::fixed);
        config.common.anchor.height.value(0.5);
    });
    expect_agreement();
}

TEST_P(graph_sampler_registered_curve_test_t, output_shaping_changes_both_traces)
{
    auto const unshaped = sample(curves, whole_domain);
    visit_active(curves, [](auto& config) { config.common.scale.output.value(3.0); });
    auto const shaped = sample(curves, whole_domain);

    EXPECT_NE(shaped.gain_points, unshaped.gain_points);
    EXPECT_NE(shaped.differential_sensitivity_points, unshaped.differential_sensitivity_points);
}

TEST_P(graph_sampler_registered_curve_test_t, traces_span_the_assessed_domain_exactly)
{
    auto const plot = sample(curves, whole_domain);

    EXPECT_EQ(plot.gain_points.front().x, 0);
    EXPECT_EQ(plot.gain_points.back().x, domain_end);
}

INSTANTIATE_TEST_SUITE_P(curves, graph_sampler_registered_curve_test_t,
    Combine(Values(model::curve_id_t::synchronous, model::curve_id_t::log_normal, model::curve_id_t::smooth_gain,
                model::curve_id_t::saturating_ramp),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity)));
static_assert(model::curves_count == 4, "update graph_sampler_registered_curve_test_t");

//
// relationship between traces
//

// The same authored function is one trace of each interpretation, so the traces are told apart, not just plotted.
TEST_F(graph_sampler_integration_test_t, interpretation_decides_which_trace_is_authored)
{
    auto const as_gain = sample(author(model::curve_id_t::synchronous, interpretation_t::gain), whole_domain);
    auto const as_sensitivity
        = sample(author(model::curve_id_t::synchronous, interpretation_t::sensitivity), whole_domain);

    EXPECT_EQ(as_gain.gain_points, as_sensitivity.differential_sensitivity_points);
    EXPECT_NE(as_gain.differential_sensitivity_points, as_sensitivity.gain_points);
}

TEST_F(graph_sampler_integration_test_t, differential_sensitivity_overshoots_authored_limit_of_gain)
{
    auto const curves = author(model::curve_id_t::smooth_gain, interpretation_t::gain);
    auto const limit = std::get<2>(curves.configs).specific.g_f.value();

    auto const plot = sample(curves, {.left = 0, .width = 15, .sample_count = 200});

    EXPECT_LT(std::ranges::max(plot.gain_points, {}, &point_t::y).y, limit);
    EXPECT_GT(std::ranges::max(plot.differential_sensitivity_points, {}, &point_t::y).y, limit);
}

//
// unassessed coordinates
//

// The view is narrower than one step of the runtime input, so most of it lies before the first query.
struct graph_sampler_first_query_test_t : graph_sampler_integration_test_t
{
    static constexpr auto first_query = target_composition_t::policy_t::sensitivity_first_query;
    static constexpr auto range = range_t{.left = 0, .width = 2 * first_query, .sample_count = 4};
};

TEST_F(graph_sampler_first_query_test_t, sensitivity_is_sampled_only_at_origin_and_from_first_query)
{
    auto const plot = sample(author(model::curve_id_t::synchronous, interpretation_t::sensitivity), range);

    EXPECT_THAT(plot.gain_points,
        ElementsAre(
            Field(&point_t::x, 0), Field(&point_t::x, 1.25 * first_query), Field(&point_t::x, 1.75 * first_query)));
}

TEST_F(graph_sampler_first_query_test_t, gain_is_sampled_everywhere)
{
    auto const plot = sample(author(model::curve_id_t::synchronous, interpretation_t::gain), range);

    EXPECT_EQ(plot.gain_points.size(), 5u);
}

//
// evaluation failure
//

// The Hill exponent of this curve is far below 1, so its slope grows without limit toward the origin. The curve is
// valid, and only a sample this close to the origin overflows.
TEST_F(graph_sampler_integration_test_t, reports_overflowing_slope_and_recovers_after_edit)
{
    static constexpr auto range = range_t{.left = 1e-318, .width = 2e-318, .sample_count = 1};
    auto curves = author(model::curve_id_t::smooth_gain, interpretation_t::gain);
    auto& config = std::get<2>(curves.configs).specific;
    config.g_t.value(1e-3);
    config.g_f.value(1e3);
    config.elasticity.value(1e-2);
    auto sampler = sampler_t{};
    sampler.update(*composition_t::create_builder()(curves).value(), range);
    ASSERT_TRUE(sampler.result());
    ASSERT_FALSE(sampler.result()->has_value());

    using sampling_error_t = pipeline::configuration::trace_sampling_error_t<scalar_t>;
    using evaluation_error_t = pipeline::configuration::target_evaluation_error_t<scalar_t>;
    using curve_error_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;
    auto const failure = sampler.result()->error();
    ASSERT_TRUE(std::holds_alternative<sampling_error_t>(failure.reason));
    auto const& detail = std::get<sampling_error_t>(failure.reason).detail;
    ASSERT_TRUE(std::holds_alternative<evaluation_error_t>(detail));
    auto const& evaluation = std::get<evaluation_error_t>(detail).detail;
    ASSERT_TRUE(std::holds_alternative<curve_error_t>(evaluation));
    EXPECT_EQ(std::get<curve_error_t>(evaluation).reason, shaping::curve_evaluation_error_t::nonfinite_derivative);

    config.elasticity.value(1.0);
    sampler.update(*composition_t::create_builder()(curves).value(), range);
    EXPECT_TRUE(sampler.result()->has_value());
}

} // namespace
} // namespace crv::ui
