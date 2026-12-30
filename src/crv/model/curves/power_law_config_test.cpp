// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "power_law_config.hpp"
#include <crv/test/test.hpp>

namespace crv::model::curves {
namespace {

struct model_curves_power_law_config_test_t : Test
{
    using real_t = float_t;
    using params_t = power_law_params_t<real_t>;
};

TEST_F(model_curves_power_law_config_test_t, constraint_rejects_nonpositive_p)
{
    auto const config = power_law_config_t{};
    EXPECT_GT(config.unit_speed.constraint()(0.0), 0.0);
}

TEST_F(model_curves_power_law_config_test_t, constraint_accepts_zero_g)
{
    auto const config = power_law_config_t{};
    EXPECT_EQ(config.power.constraint()(0.0), 0.0);
}

TEST_F(model_curves_power_law_config_test_t, constraint_rejects_negative_g)
{
    auto const config = power_law_config_t{};
    EXPECT_EQ(config.power.constraint()(-1.0), 0.0);
}

TEST_F(model_curves_power_law_config_test_t, to_params_preserves_p_and_g)
{
    auto config = power_law_config_t{};
    config.unit_speed.value(3.5);
    config.power.value(0.25);

    EXPECT_EQ(to_params<real_t>(config), (params_t{3.5, 0.25}));
}

} // namespace
} // namespace crv::model::curves
