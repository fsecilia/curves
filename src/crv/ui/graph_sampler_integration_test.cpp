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
    auto const curve = model::curves::create_composed_curve<scalar_t>(model::curves::smooth_gain_t::config_t{});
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

TEST_F(graph_sampler_integration_test_t, rejects_nonfinite_legacy_log_normal_preview_and_recovers_after_edit)
{
    auto config = model::curves::log_normal_t::config_t{};
    sampler.update(model::curves::create_composed_curve<scalar_t>(config), 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());

    // The preview can construct this invalid authored configuration before the compiler validates it.
    ASSERT_FALSE(config.max_accel.value(0.0));
    sampler.update(model::curves::create_composed_curve<scalar_t>(config), 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result());
    ASSERT_FALSE(sampler.result()->has_value());
    EXPECT_EQ(
        sampler.result()->error(), (graph_sample_failure_t<scalar_t>{graph_sample_error_t::nonfinite_primal, 0.5}));

    ASSERT_FALSE(config.max_accel.value(0.2));
    sampler.update(model::curves::create_composed_curve<scalar_t>(config), 0.0, 3.0, 3);
    ASSERT_TRUE(sampler.result());
    ASSERT_TRUE(sampler.result()->has_value());
    EXPECT_EQ(sampler.result()->value()->function_points.size(), 3u);
    EXPECT_EQ(sampler.result()->value()->derivative_points.size(), 3u);
}

} // namespace
} // namespace crv::ui
