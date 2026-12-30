// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "saturating_ramp_config.hpp"
#include <crv/test/test.hpp>

namespace crv::model::curves {
namespace {

struct model_curves_saturating_ramp_config_test_t : Test
{
    using real_t = float_t;
    using params_t = saturating_ramp_params_t<real_t>;
    using profile_t = saturating_ramp_profile_t;
};

TEST_F(model_curves_saturating_ramp_config_test_t, to_params_is_passthrough)
{
    auto const config = saturating_ramp_config_t{
        .baseline{"baseline", 0.75},
        .limit{"limit", 3.0},
        .slope{"slope", 0.2},
        .sharpness{"sharpness", 2.5},
        .profile{"profile", profile_t::tanh},
    };

    EXPECT_EQ(to_params<real_t>(config), (params_t{0.75, 3.0, 0.2, 2.5, profile_t::tanh}));
}

} // namespace
} // namespace crv::model::curves
