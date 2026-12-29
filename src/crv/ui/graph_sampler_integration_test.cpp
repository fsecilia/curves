// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sampler.hpp"
#include <crv/model/composed_curve.hpp>
#include <crv/test/test.hpp>
#include <vector>

namespace crv::ui {
namespace {

struct graph_sampler_integration_test_t : Test
{
    using scalar_t = float_t;
    struct point_t
    {
        scalar_t x;
        scalar_t y;
    };
    graph_sampler_t<scalar_t, std::vector<point_t>> sampler;
};

TEST_F(graph_sampler_integration_test_t, samples_raw_composed_smooth_gain_at_its_default_midpoint)
{
    auto const curve = model::curves::create_composed_curve<scalar_t>(model::curves::smooth_gain_config_t{}).value();
    sampler.update(curve, 0.0, 10.0, 1);

    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    auto const& plot = *sampler.result()->value();
    ASSERT_EQ(plot.function_points.size(), 1u);
    ASSERT_EQ(plot.derivative_points.size(), 1u);
    EXPECT_DOUBLE_EQ(plot.function_points.front().x, 5.0);
    EXPECT_DOUBLE_EQ(plot.function_points.front().y, 1.0);
    EXPECT_DOUBLE_EQ(plot.derivative_points.front().x, 5.0);
    EXPECT_DOUBLE_EQ(plot.derivative_points.front().y, 0.2);
}

// The Hill exponent of this curve is far below 1, so its slope grows without limit toward the origin. The curve is
// valid, and only a sample this close to the origin overflows.
TEST_F(graph_sampler_integration_test_t, reports_overflowing_smooth_gain_slope_and_recovers_after_edit)
{
    static constexpr auto width = scalar_t{2e-318};
    auto config = model::curves::smooth_gain_config_t{};
    config.g_t.value(1e-3);
    config.g_f.value(1e3);
    config.elasticity.value(1e-2);
    sampler.update(model::curves::create_composed_curve<scalar_t>(config).value(), 0.0, width, 1);
    ASSERT_TRUE(sampler.result());
    ASSERT_FALSE(sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->error(),
        (graph_sample_failure_t<scalar_t>{shaping::curve_evaluation_error_t::nonfinite_derivative, width / 2}));

    config.elasticity.value(1.0);
    sampler.update(model::curves::create_composed_curve<scalar_t>(config).value(), 0.0, width, 1);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.size(), 1u);
    EXPECT_EQ(sampler.result()->value()->derivative_points.size(), 1u);
}

} // namespace
} // namespace crv::ui
