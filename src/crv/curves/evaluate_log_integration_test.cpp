// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/curves/concepts.hpp>
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/log_normal/log_normal.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp.hpp>
#include <crv/curves/smooth_gain/smooth_gain.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>
#include <tuple>

namespace crv::curves {
namespace {

using scalar_t = float_t;

struct power_law_case_t
{
    using curve_t = power_law_t<scalar_t>;
    static auto create() -> curve_t { return curve_t::construct({.unit_speed = 1.0, .power = 1.0}).value(); }
};

struct synchronous_case_t
{
    using curve_t = synchronous_t<scalar_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.motivity = 1.5, .gamma = 1.0, .smooth = 0.5, .sync_speed = 5.0}).value();
    }
};

/// slope peaks at 0.2, at an input of 5
struct log_normal_case_t
{
    using curve_t = log_normal_t<scalar_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct(
            {.baseline = 2.0 / 3.0, .limit = 1.5, .mu = 1.7094438137739196, .sigma = 0.31623709671671885})
            .value();
    }
};

struct smooth_gain_case_t
{
    using curve_t = smooth_gain_t<scalar_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.g_t = 2.0 / 3.0, .g_f = 3.0 / 2.0, .v_50 = 5.0, .elasticity = 1.0}).value();
    }
};

struct expm1_case_t
{
    using curve_t = expm1_t<scalar_t>;
    static auto create() -> curve_t { return curve_t::construct({.speed_scale = 4.0}).value(); }
};

struct reversed_hyperbola_case_t
{
    using curve_t = reversed_hyperbola_t<scalar_t>;
    static auto create() -> curve_t { return curve_t::construct({.pole_speed = 4.0, .numerator = 3.0}).value(); }
};

struct saturating_ramp_case_t
{
    using curve_t = saturating_ramp_t<scalar_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.baseline = 1.0,
                                      .limit = 1.5,
                                      .slope = 0.1,
                                      .sharpness = 1.0,
                                      .profile = saturating_ramp_profile_t::exponential})
            .value();
    }
};

template <typename case_t> struct evaluate_log_test_t : Test
{
    using curve_t = case_t::curve_t;
    using scalar_t = curve_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;

    static constexpr auto x = scalar_t{0.37};
    static constexpr auto dx = scalar_t{1.3};
    static constexpr auto log_x = jet_t{-0.9942522733438669, dx / x};

    curve_t sut = case_t::create();

    static_assert(is_log_native_curve<curve_t, scalar_t>);
};

using cases_t = Types<power_law_case_t, synchronous_case_t, log_normal_case_t, smooth_gain_case_t, expm1_case_t,
    reversed_hyperbola_case_t, saturating_ramp_case_t>;
TYPED_TEST_SUITE(evaluate_log_test_t, cases_t);

TYPED_TEST(evaluate_log_test_t, scalar_matches_linear_coordinate)
{
    EXPECT_NEAR(this->sut.evaluate_log(this->log_x.f), this->sut(this->x), 1e-14);
}

TYPED_TEST(evaluate_log_test_t, jet_primal_matches_linear_coordinate)
{
    EXPECT_NEAR(this->sut.evaluate_log(this->log_x).f, this->sut(this->x), 1e-14);
}

TYPED_TEST(evaluate_log_test_t, jet_tangent_matches_linear_coordinate)
{
    using jet_t = TestFixture::jet_t;
    EXPECT_NEAR(this->sut.evaluate_log(this->log_x).df, this->sut(jet_t{this->x, this->dx}).df, 1e-14);
}

TYPED_TEST(evaluate_log_test_t, jet_is_finite_far_below_smallest_representable_coordinate)
{
    using jet_t = TestFixture::jet_t;
    auto const actual = this->sut.evaluate_log(jet_t{-1e18, 1e36});
    EXPECT_TRUE(std::isfinite(actual.f) && std::isfinite(actual.df));
}

TYPED_TEST(evaluate_log_test_t, reaches_origin_value_at_lowest_logarithm)
{
    using scalar_t = TestFixture::scalar_t;
    EXPECT_NEAR(this->sut.evaluate_log(std::numeric_limits<scalar_t>::lowest()), this->sut(scalar_t{0}), 1e-15);
}

/// parameters that keep the curve material where the input is smaller than the smallest normal scalar
struct evaluate_log_below_normal_input_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    static constexpr auto denorm_min = std::numeric_limits<scalar_t>::denorm_min();

    static auto expect_near_relative(jet_t actual, jet_t expected) -> void
    {
        // the exponent is a difference of logarithms near 745, so it carries about 1e-13 of rounding error
        EXPECT_NEAR(actual.f, expected.f, 2e-13 * expected.f);
        EXPECT_NEAR(actual.df, expected.df, 2e-13 * expected.df);
    }
};

TEST_F(evaluate_log_below_normal_input_test_t, expm1_with_smallest_speed_scale)
{
    auto const sut = expm1_t<scalar_t>::construct(expm1_params_t<scalar_t>{.speed_scale = denorm_min}).value();
    expect_near_relative(sut.evaluate_log(jet_t{-745.0, 1.0}), jet_t{0.7704790283768383, 1.0113864060546776});
}

TEST_F(evaluate_log_below_normal_input_test_t, reversed_hyperbola_with_subnormal_pole_speed)
{
    using params_t = reversed_hyperbola_params_t<scalar_t>;
    auto const sut
        = reversed_hyperbola_t<scalar_t>::construct(params_t{.pole_speed = 8 * denorm_min, .numerator = 8 * denorm_min})
              .value();
    expect_near_relative(sut.evaluate_log(jet_t{-745.0, 1.0}), jet_t{1.0768972113493074, 0.0828103924626074});
}

TEST_F(evaluate_log_below_normal_input_test_t, saturating_ramp_with_extreme_slope)
{
    using params_t = saturating_ramp_params_t<scalar_t>;
    auto const sut = saturating_ramp_t<scalar_t>::construct(params_t{.baseline = 1.0,
                                                                .limit = 3.0,
                                                                .slope = 1e308,
                                                                .sharpness = 1.0,
                                                                .profile = saturating_ramp_profile_t::exponential})
                         .value();
    expect_near_relative(sut.evaluate_log(jet_t{-709.0, 1.0}), jet_t{1.9115476713856197, 0.6622039207146093});
}

/// an error in log(x) grows without limit toward the pole, so the evaluator has to stop before it dominates
struct reversed_hyperbola_near_pole_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    static constexpr auto error_bound = log_coordinate_error_bound<scalar_t>;
    static constexpr auto sqrt_epsilon = scalar_t{0x1p-26};

    // 1 - x/a at the closest accepted input
    static constexpr auto least_distance = error_bound / sqrt_epsilon;

    // unit pole, so log(x) is log(1 - distance)
    reversed_hyperbola_t<scalar_t> const sut = reversed_hyperbola_t<scalar_t>::construct(
        reversed_hyperbola_params_t<scalar_t>{.pole_speed = 1.0, .numerator = 1.0})
                                                   .value();
};

TEST_F(reversed_hyperbola_near_pole_test_t, scalar_is_accurate_at_least_distance)
{
    auto constexpr distance = 1.001 * least_distance;
    EXPECT_NEAR(sut.evaluate_log(std::log1p(-distance)) * distance, 1.0, 1e-11);
}

TEST_F(reversed_hyperbola_near_pole_test_t, largest_error_in_logarithm_keeps_half_of_the_digits)
{
    auto constexpr distance = 1.001 * least_distance;
    auto const log_x = std::log1p(-distance);
    auto const exact = sut.evaluate_log(jet_t{log_x, 1.0});
    auto const perturbed = sut.evaluate_log(jet_t{log_x - error_bound, 1.0});
    EXPECT_NEAR(perturbed.f / exact.f, 1.0, sqrt_epsilon);
    EXPECT_NEAR(perturbed.df / exact.df, 1.0, 2.0 * sqrt_epsilon);
}

TEST_F(reversed_hyperbola_near_pole_test_t, scalar_is_nan_within_least_distance)
{
    EXPECT_TRUE(std::isnan(sut.evaluate_log(std::log1p(-0.999 * least_distance))));
}

TEST_F(reversed_hyperbola_near_pole_test_t, jet_is_nan_within_least_distance)
{
    auto const actual = sut.evaluate_log(jet_t{std::log1p(-0.999 * least_distance), 1.0});
    EXPECT_TRUE(std::isnan(actual.f) && std::isnan(actual.df));
}

TEST_F(reversed_hyperbola_near_pole_test_t, scalar_is_nan_at_pole)
{
    EXPECT_TRUE(std::isnan(sut.evaluate_log(0.0)));
}

TEST_F(reversed_hyperbola_near_pole_test_t, scalar_is_nan_past_pole)
{
    EXPECT_TRUE(std::isnan(sut.evaluate_log(1.0)));
}

/// the ramp repeats its branches in both forms, so compare them on both sides of the knee and past both limits of z
struct saturating_ramp_evaluate_log_param_t
{
    float_t sharpness;
    float_t knee_multiple;
};

struct saturating_ramp_evaluate_log_test_t
    : Test,
      WithParamInterface<std::tuple<saturating_ramp_profile_t, saturating_ramp_evaluate_log_param_t>>
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
};

TEST_P(saturating_ramp_evaluate_log_test_t, matches_linear_coordinate)
{
    auto const [profile, param] = GetParam();
    auto const sut = saturating_ramp_t<scalar_t>::construct(
        saturating_ramp_params_t<scalar_t>{
            .baseline = 1.0, .limit = 3.0, .slope = 0.25, .sharpness = param.sharpness, .profile = profile})
                         .value();
    auto const x = 8.0 * param.knee_multiple;

    auto const expected = sut(jet_t{x, 1.0});
    auto const actual = sut.evaluate_log(jet_t{std::log(x), 1.0 / x});
    EXPECT_NEAR(actual.f, expected.f, 1e-14);
    EXPECT_NEAR(actual.df, expected.df, 1e-14);
}

INSTANTIATE_TEST_SUITE_P(branches, saturating_ramp_evaluate_log_test_t,
    Combine(Values(saturating_ramp_profile_t::arctan, saturating_ramp_profile_t::tanh,
                saturating_ramp_profile_t::exponential),
        Values(saturating_ramp_evaluate_log_param_t{1.0, 0.5}, saturating_ramp_evaluate_log_param_t{1.0, 3.0},
            saturating_ramp_evaluate_log_param_t{0.125, 0.5}, saturating_ramp_evaluate_log_param_t{0.125, 3.0},
            saturating_ramp_evaluate_log_param_t{16.0, 0.9}, saturating_ramp_evaluate_log_param_t{16.0, 1.1},
            saturating_ramp_evaluate_log_param_t{16.0, 1e-21}, saturating_ramp_evaluate_log_param_t{16.0, 1e20})));

} // namespace
} // namespace crv::curves
