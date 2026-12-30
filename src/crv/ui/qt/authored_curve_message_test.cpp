// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_curve_message.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>

namespace crv::qt {
namespace {

using namespace model::curves;

struct authored_curve_message_case_t
{
    model::authored_curve_error_t error;
    char const* message;
};

struct authored_curve_message_test_t : TestWithParam<authored_curve_message_case_t>
{
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(authored_curve_message_test_t, describes_reason)
{
    EXPECT_EQ(authored_curve_error_message(GetParam().error), GetParam().message);
}

authored_curve_message_case_t const parameter_cases[] = {
    {authored_parameter_error_t{"accel_peak"}, "Curve parameter accel_peak is outside the supported range."},
};
INSTANTIATE_TEST_SUITE_P(parameter, authored_curve_message_test_t, ValuesIn(parameter_cases));

auto constexpr synchronous_motivity = "Synchronous motivity must be finite and at least 1.";
auto constexpr synchronous_gamma = "Synchronous gamma must be finite and positive.";
auto constexpr synchronous_smooth = "Synchronous smooth must be finite and positive.";
auto constexpr synchronous_sync_speed = "Synchronous sync_speed must be finite and positive.";
authored_curve_message_case_t const synchronous_cases[] = {
    {synchronous_error_t::motivity_not_finite, synchronous_motivity},
    {synchronous_error_t::motivity_below_one, synchronous_motivity},
    {synchronous_error_t::gamma_not_finite, synchronous_gamma},
    {synchronous_error_t::gamma_not_positive, synchronous_gamma},
    {synchronous_error_t::smooth_not_finite, synchronous_smooth},
    {synchronous_error_t::smooth_not_positive, synchronous_smooth},
    {synchronous_error_t::sync_speed_not_finite, synchronous_sync_speed},
    {synchronous_error_t::sync_speed_not_positive, synchronous_sync_speed},
    {synchronous_error_t::derived_parameter_not_finite, "The synchronous parameters do not define a valid curve."},
};
INSTANTIATE_TEST_SUITE_P(synchronous, authored_curve_message_test_t, ValuesIn(synchronous_cases));

auto constexpr log_normal_baseline = "Log-normal baseline must be finite and nonnegative.";
auto constexpr log_normal_limit = "Log-normal limit must be finite and above the baseline.";
auto constexpr log_normal_solution = "The log-normal parameters do not define a valid curve.";
authored_curve_message_case_t const log_normal_cases[] = {
    {log_normal_error_t::baseline_not_finite, log_normal_baseline},
    {log_normal_error_t::baseline_negative, log_normal_baseline},
    {log_normal_error_t::limit_not_finite, log_normal_limit},
    {log_normal_error_t::limit_not_above_baseline, log_normal_limit},
    {log_normal_error_t::mu_not_finite, log_normal_solution},
    {log_normal_error_t::sigma_not_finite, log_normal_solution},
    {log_normal_error_t::sigma_not_positive, log_normal_solution},
    {log_normal_error_t::transition_rate_not_finite, log_normal_solution},
    {log_normal_error_t::transition_rate_not_positive, log_normal_solution},
};
INSTANTIATE_TEST_SUITE_P(log_normal, authored_curve_message_test_t, ValuesIn(log_normal_cases));

auto constexpr smooth_gain_g_t = "Smooth gain g_t must be finite and positive.";
auto constexpr smooth_gain_g_f = "Smooth gain g_f must be finite and above g_t.";
auto constexpr smooth_gain_v_50 = "Smooth gain v_50 must be finite and positive.";
auto constexpr smooth_gain_elasticity = "Smooth gain elasticity must be finite and positive.";
authored_curve_message_case_t const smooth_gain_cases[] = {
    {smooth_gain_error_t::g_t_not_finite, smooth_gain_g_t},
    {smooth_gain_error_t::g_t_not_positive, smooth_gain_g_t},
    {smooth_gain_error_t::g_f_not_finite, smooth_gain_g_f},
    {smooth_gain_error_t::g_f_not_above_g_t, smooth_gain_g_f},
    {smooth_gain_error_t::v_50_not_finite, smooth_gain_v_50},
    {smooth_gain_error_t::v_50_not_positive, smooth_gain_v_50},
    {smooth_gain_error_t::elasticity_not_finite, smooth_gain_elasticity},
    {smooth_gain_error_t::elasticity_not_positive, smooth_gain_elasticity},
    {smooth_gain_error_t::hill_exponent_not_finite,
        "Smooth gain g_t and g_f are too close together for this elasticity."},
    {smooth_gain_error_t::hill_exponent_not_positive, "Smooth gain g_t and g_f are too far apart for this elasticity."},
};
INSTANTIATE_TEST_SUITE_P(smooth_gain, authored_curve_message_test_t, ValuesIn(smooth_gain_cases));

auto constexpr saturating_ramp_baseline = "Saturating ramp baseline must be finite and nonnegative.";
auto constexpr saturating_ramp_limit = "Saturating ramp limit must be finite and above the baseline.";
auto constexpr saturating_ramp_slope = "Saturating ramp slope must be finite and positive.";
auto constexpr saturating_ramp_sharpness = "Saturating ramp sharpness must be finite and positive.";
authored_curve_message_case_t const saturating_ramp_cases[] = {
    {saturating_ramp_error_t::baseline_not_finite, saturating_ramp_baseline},
    {saturating_ramp_error_t::baseline_negative, saturating_ramp_baseline},
    {saturating_ramp_error_t::limit_not_finite, saturating_ramp_limit},
    {saturating_ramp_error_t::limit_not_above_baseline, saturating_ramp_limit},
    {saturating_ramp_error_t::slope_not_finite, saturating_ramp_slope},
    {saturating_ramp_error_t::slope_not_positive, saturating_ramp_slope},
    {saturating_ramp_error_t::sharpness_not_finite, saturating_ramp_sharpness},
    {saturating_ramp_error_t::sharpness_not_positive, saturating_ramp_sharpness},
    {saturating_ramp_error_t::profile_invalid, "The selected saturating ramp profile is invalid."},
};
INSTANTIATE_TEST_SUITE_P(saturating_ramp, authored_curve_message_test_t, ValuesIn(saturating_ramp_cases));

} // namespace
} // namespace crv::qt
