// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_curve.hpp"
#include <crv/test/test.hpp>
#include <limits>
#include <tuple>

namespace crv::model::curves {
namespace {

struct authored_curve_test_t : Test
{
    using scalar_t = float_t;
    using sut_t = authored_curve_factory_t<scalar_t>;

    static constexpr auto nan = std::numeric_limits<scalar_t>::quiet_NaN();

    sut_t const sut{};

    /// returns nothing if the config unexpectedly produces a curve
    auto find_error(auto const& config) const -> std::optional<sut_t::error_t>
    {
        auto const result = sut(config);
        if (result) return std::nullopt;
        return result.error();
    }
};

//
// every authored curve
//

template <typename config_t> struct authored_curve_default_test_t : authored_curve_test_t
{
    using curve_t = config_t::template curve_t<scalar_t>;
    static_assert(std::same_as<typename sut_t::result_t<config_t>::value_type, curve_t>);

    /// converts a valid config, whether or not its conversion can fail
    static auto convert(config_t const& config) -> curve_t::params_t
    {
        auto const params = to_params<scalar_t>(config);
        if constexpr (requires { params.value(); }) return params.value();
        else return params;
    }
};

using configs_t = Types<synchronous_config_t, log_normal_config_t, smooth_gain_config_t, saturating_ramp_config_t>;
static_assert(std::tuple_size_v<curve_configs_t> == 4, "update configs_t");
TYPED_TEST_SUITE(authored_curve_default_test_t, configs_t);

TYPED_TEST(authored_curve_default_test_t, creates_curve_with_converted_params)
{
    using scalar_t = TestFixture::scalar_t;
    auto const config = TypeParam{};
    auto const expected = TestFixture::curve_t::construct(TestFixture::convert(config)).value();

    auto const actual = this->sut(config);

    ASSERT_TRUE(actual);
    EXPECT_EQ((*actual)(scalar_t{7}), expected(scalar_t{7}));
}

//
// authored constraints
//

// Synchronous has no relationship between parameters, so every combination of its extremes is a curve.
struct authored_curve_synchronous_range_test_t : authored_curve_test_t,
                                                 WithParamInterface<std::tuple<float_t, float_t, float_t, float_t>>
{};

TEST_P(authored_curve_synchronous_range_test_t, creates_curve_through_sync_speed)
{
    auto const [motivity, gamma, smooth, sync_speed] = GetParam();
    auto config = synchronous_config_t{};
    config.motivity.value(motivity);
    config.gamma.value(gamma);
    config.smooth.value(smooth);
    config.sync_speed.value(sync_speed);

    auto const actual = sut(config);

    ASSERT_TRUE(actual);
    EXPECT_EQ((*actual)(sync_speed), scalar_t{1});
}

INSTANTIATE_TEST_SUITE_P(corners, authored_curve_synchronous_range_test_t,
    Combine(Values(1.0, 1e3), Values(1e-3, 1e3), Values(1.0 / 16, 1.0), Values(1e-3, 1e3)));

TEST_F(authored_curve_test_t, constraint_violation_names_parameter)
{
    auto config = synchronous_config_t{};
    config.gamma.value(nan);
    EXPECT_EQ(find_error(config), sut_t::error_t{authored_parameter_error_t{"gamma"}});
}

// The curve would reject this sharpness too. The authored range is reported because it is checked first.
TEST_F(authored_curve_test_t, constraint_violation_precedes_curve_rejection)
{
    auto config = saturating_ramp_config_t{};
    config.limit.value(0.5);
    config.sharpness.value(nan);
    EXPECT_EQ(find_error(config), sut_t::error_t{authored_parameter_error_t{"sharpness"}});
}

//
// relationships that each curve rejects
//

TEST_F(authored_curve_test_t, log_normal_limit_below_baseline_is_rejected)
{
    auto config = log_normal_config_t{};
    config.baseline.value(2.0);
    config.limit.value(1.0);
    EXPECT_EQ(find_error(config), sut_t::error_t{log_normal_error_t::limit_not_above_baseline});
}

TEST_F(authored_curve_test_t, log_normal_zero_acceleration_names_parameter)
{
    auto config = log_normal_config_t{};
    config.max_accel.value(0.0);
    EXPECT_EQ(find_error(config), sut_t::error_t{authored_parameter_error_t{"max_accel"}});
}

// the rise is too small for the authored slope, so the solved width rounds to 0
TEST_F(authored_curve_test_t, log_normal_without_representable_width_is_rejected)
{
    auto config = log_normal_config_t{};
    config.baseline.value(0.0);
    config.limit.value(std::numeric_limits<scalar_t>::denorm_min());
    EXPECT_EQ(find_error(config), sut_t::error_t{log_normal_error_t::sigma_not_positive});
}

TEST_F(authored_curve_test_t, smooth_gain_with_reversed_gains_is_rejected)
{
    auto config = smooth_gain_config_t{};
    config.g_t.value(1.5);
    config.g_f.value(0.5);
    EXPECT_EQ(find_error(config), sut_t::error_t{smooth_gain_error_t::g_f_not_above_g_t});
}

TEST_F(authored_curve_test_t, saturating_ramp_limit_below_baseline_is_rejected)
{
    auto config = saturating_ramp_config_t{};
    config.baseline.value(2.0);
    config.limit.value(1.0);
    EXPECT_EQ(find_error(config), sut_t::error_t{saturating_ramp_error_t::limit_not_above_baseline});
}

TEST_F(authored_curve_test_t, saturating_ramp_with_unknown_profile_is_rejected)
{
    auto config = saturating_ramp_config_t{};
    config.profile.value(static_cast<saturating_ramp_profile_t>(99));
    EXPECT_EQ(find_error(config), sut_t::error_t{saturating_ramp_error_t::profile_invalid});
}

} // namespace
} // namespace crv::model::curves
