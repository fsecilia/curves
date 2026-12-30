// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises authored curve construction at float128 precision
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/model/authored_curve.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <optional>

namespace crv::model {
namespace {

struct float128_authored_curve_test_t : Test
{
    using scalar_t = float128_t;
    using sut_t = authored_curve_factory_t<scalar_t>;

    sut_t const sut{};

    /// returns nothing if the config unexpectedly produces a curve
    auto find_error(auto const& config) const -> std::optional<sut_t::error_t>
    {
        auto const result = sut(config);
        if (result) return std::nullopt;
        return result.error();
    }
};

TEST_F(float128_authored_curve_test_t, synchronous_passes_through_sync_speed)
{
    auto const config = curves::synchronous_config_t{};
    auto const curve = sut(config);
    ASSERT_TRUE(curve);
    EXPECT_EQ((*curve)(scalar_t{config.sync_speed.value()}), scalar_t{1});
}

TEST_F(float128_authored_curve_test_t, log_normal_starts_at_baseline)
{
    auto const config = curves::log_normal_config_t{};
    auto const curve = sut(config);
    ASSERT_TRUE(curve);
    EXPECT_EQ((*curve)(scalar_t{0}), scalar_t{config.baseline.value()});
}

TEST_F(float128_authored_curve_test_t, saturating_ramp_starts_at_baseline)
{
    auto const config = curves::saturating_ramp_config_t{};
    auto const curve = sut(config);
    ASSERT_TRUE(curve);
    EXPECT_EQ((*curve)(scalar_t{0}), scalar_t{config.baseline.value()});
}

// In binary64, the logarithms of these gains round to the same value, so there is no finite Hill exponent.
TEST_F(float128_authored_curve_test_t, smooth_gain_resolves_adjacent_binary64_gains)
{
    auto config = curves::smooth_gain_config_t{};
    config.g_t.value(512.0);
    config.g_f.value(std::nextafter(512.0, 1024.0));
    auto const curve = sut(config);
    ASSERT_TRUE(curve);
    EXPECT_EQ((*curve)(scalar_t{0}), scalar_t{512});
}

TEST_F(float128_authored_curve_test_t, smooth_gain_with_reversed_gains_is_rejected)
{
    auto config = curves::smooth_gain_config_t{};
    config.g_f.value(0.5);
    EXPECT_EQ(find_error(config), sut_t::error_t{curves::smooth_gain_error_t::g_f_not_above_g_t});
}

} // namespace
} // namespace crv::model
