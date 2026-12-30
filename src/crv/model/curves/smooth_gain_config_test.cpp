// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "smooth_gain_config.hpp"
#include <crv/test/test.hpp>

namespace crv::model::curves {
namespace {

struct model_curves_smooth_gain_config_test_t : Test
{
    using real_t = float_t;
    using params_t = smooth_gain_params_t<real_t>;
};

TEST_F(model_curves_smooth_gain_config_test_t, converts_to_params)
{
    auto const config = smooth_gain_config_t{
        .g_t{"g_t", 0.75},
        .g_f{"g_f", 3.0},
        .v_50{"v_50", 12.0},
        .elasticity{"elasticity", 1.25},
    };

    EXPECT_EQ(to_params<real_t>(config), (params_t{0.75, 3.0, 12.0, 1.25}));
}

} // namespace
} // namespace crv::model::curves
