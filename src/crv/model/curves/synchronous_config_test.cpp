// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "synchronous_config.hpp"
#include <crv/test/test.hpp>

namespace crv::model::curves {
namespace {

struct model_curves_synchronous_config_test_t : Test
{
    using real_t = float_t;
    using params_t = synchronous_params_t<real_t>;
};

TEST_F(model_curves_synchronous_config_test_t, to_params_is_passthrough)
{
    auto const expected = params_t{.motivity = 2.0, .gamma = 3.0, .smooth = 0.33, .sync_speed = 5.0};

    auto input = synchronous_config_t{};
    input.motivity.value(expected.motivity);
    input.gamma.value(expected.gamma);
    input.smooth.value(expected.smooth);
    input.sync_speed.value(expected.sync_speed);

    auto const actual = to_params<real_t>(input);

    EXPECT_EQ(expected, actual);
}

} // namespace
} // namespace crv::model::curves
