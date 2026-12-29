// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "saturating_ramp.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/curves/test.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <complex>
#include <limits>
#include <ostream>
#include <string_view>

namespace crv::model::curves {

template <std::floating_point real_t>
auto operator<<(std::ostream& out, saturating_ramp_params_t<real_t> const& src) -> std::ostream&
{
    return out << "{baseline = " << src.baseline << ", limit = " << src.limit << ", slope = " << src.slope
               << ", sharpness = " << src.sharpness << ", profile = " << *reflection::to_string(src.profile) << "}";
}

namespace {

using profile_t = saturating_ramp_profile_t;

struct model_curves_saturating_ramp_test_t : Test
{
    using real_t = float_t;
    using jet_t = crv::jet_t<real_t>;
    using params_t = saturating_ramp_params_t<real_t>;
    using sut_t = saturating_ramp_t<real_t>;
    using complex_sut_t = saturating_ramp_t<std::complex<real_t>>;

    static_assert(is_curve<sut_t, real_t>);

    static constexpr auto max_input = std::numeric_limits<real_t>::max();
    static constexpr auto df = real_t{1.3};
    static constexpr auto tolerance = real_t{1e-13};
};

//
// reference values
//

// The expected values were computed from the closed forms with 50 significant digits. The knee is at x = 8, so each
// curve is sampled on the ramp, at the knee, and in the tail.
struct reference_case_t
{
    std::string_view name;
    profile_t profile;
    float_t sharpness;
    float_t input;
    float_t value;
    float_t derivative;

    friend auto operator<<(std::ostream& out, reference_case_t const& src) -> std::ostream& { return out << src.name; }
};

struct model_curves_saturating_ramp_reference_test_t : model_curves_saturating_ramp_test_t,
                                                       WithParamInterface<reference_case_t>
{
    sut_t const sut = sut_t::construct(params_t{.baseline = 1.0,
                                           .limit = 3.0,
                                           .slope = 0.25,
                                           .sharpness = GetParam().sharpness,
                                           .profile = GetParam().profile})
                          .value();
};

TEST_P(model_curves_saturating_ramp_reference_test_t, value)
{
    EXPECT_NEAR(sut(GetParam().input), GetParam().value, tolerance);
}

TEST_P(model_curves_saturating_ramp_reference_test_t, derivative)
{
    EXPECT_NEAR(sut(jet_t{GetParam().input, df}).df, df * GetParam().derivative, tolerance);
}

reference_case_t const reference_cases[] = {
    {"arctan_k_0.125_x_2", profile_t::arctan, 0.125, 2.0, 1.0283707887146247, 0.007397863542487901},
    {"arctan_k_0.125_x_8", profile_t::arctan, 0.125, 8.0, 1.0556598566471107, 0.0031396699969535586},
    {"arctan_k_0.125_x_24", profile_t::arctan, 0.125, 24.0, 1.0887509348276299, 0.001474340646488844},
    {"arctan_k_0.5_x_2", profile_t::arctan, 0.5, 2.0, 1.359288715708113, 0.1310711139204011},
    {"arctan_k_0.5_x_8", profile_t::arctan, 0.5, 8.0, 1.816879538099725, 0.04607867018339005},
    {"arctan_k_0.5_x_24", profile_t::arctan, 0.5, 24.0, 2.203626634197531, 0.013326530346573336},
    {"arctan_k_1_x_2", profile_t::arctan, 1.0, 2.0, 1.4764420111501124, 0.21659788392969986},
    {"arctan_k_1_x_8", profile_t::arctan, 1.0, 8.0, 2.2781858535437833, 0.07210010978550023},
    {"arctan_k_1_x_24", profile_t::arctan, 1.0, 24.0, 2.7337596984958616, 0.010772792797003721},
    {"arctan_k_2_x_2", profile_t::arctan, 2.0, 2.0, 1.4992007838792536, 0.24800985799930722},
    {"arctan_k_2_x_8", profile_t::arctan, 2.0, 8.0, 2.5988657564309663, 0.0901890724665267},
    {"arctan_k_2_x_24", profile_t::arctan, 2.0, 24.0, 2.954526278818236, 0.0038208271520583036},
    {"arctan_k_16_x_2", profile_t::arctan, 16.0, 2.0, 1.5, 0.25},
    {"arctan_k_16_x_8", profile_t::arctan, 16.0, 8.0, 2.944812540934091, 0.10970329340197355},
    {"arctan_k_16_x_24", profile_t::arctan, 16.0, 24.0, 2.9999999988231254, 7.845830621776062e-10},
    {"tanh_k_0.125_x_2", profile_t::tanh, 0.125, 2.0, 1.0984144375840557, 0.03189595350576233},
    {"tanh_k_0.125_x_8", profile_t::tanh, 0.125, 8.0, 1.22636997272975, 0.015603714182104959},
    {"tanh_k_0.125_x_24", profile_t::tanh, 0.125, 24.0, 1.3963358033533062, 0.007718657744844962},
    {"tanh_k_0.5_x_2", profile_t::tanh, 0.5, 2.0, 1.4271045340681452, 0.18171549534589682},
    {"tanh_k_0.5_x_8", profile_t::tanh, 0.5, 8.0, 2.160051316771948, 0.07996250105615306},
    {"tanh_k_0.5_x_24", profile_t::tanh, 0.5, 24.0, 2.764560786838084, 0.015959948933367968},
    {"tanh_k_1_x_2", profile_t::tanh, 1.0, 2.0, 1.4898373248074182, 0.2350037122015945},
    {"tanh_k_1_x_8", profile_t::tanh, 1.0, 8.0, 2.5231883119115297, 0.10499358540350652},
    {"tanh_k_1_x_24", profile_t::tanh, 1.0, 24.0, 2.990109507373461, 0.0024665092913600476},
    {"tanh_k_2_x_2", profile_t::tanh, 2.0, 2.0, 1.499674881287873, 0.24918800638104163},
    {"tanh_k_2_x_8", profile_t::tanh, 2.0, 8.0, 2.7453872417956595, 0.12030978901334104},
    {"tanh_k_2_x_24", profile_t::tanh, 2.0, 24.0, 2.9999999695400406, 4.5689938538281055e-08},
    {"tanh_k_16_x_2", profile_t::tanh, 16.0, 2.0, 1.5, 0.25},
    {"tanh_k_16_x_8", profile_t::tanh, 16.0, 8.0, 2.9662454055920904, 0.13553357342744377},
    {"tanh_k_16_x_24", profile_t::tanh, 16.0, 24.0, 3.0, 0.0},
    {"exponential_k_0.125_x_2", profile_t::exponential, 0.125, 2.0, 1.0218751479121029, 0.006975923435749109},
    {"exponential_k_0.125_x_8", profile_t::exponential, 0.125, 8.0, 1.0509834615319338, 0.0037088983808942232},
    {"exponential_k_0.125_x_24", profile_t::exponential, 0.125, 24.0, 1.0941305043185843, 0.002093379436890338},
    {"exponential_k_0.5_x_2", profile_t::exponential, 0.5, 2.0, 1.309636243492351, 0.11932560927059555},
    {"exponential_k_0.5_x_8", profile_t::exponential, 0.5, 8.0, 1.799152801787456, 0.05813603948370741},
    {"exponential_k_0.5_x_24", profile_t::exponential, 0.5, 24.0, 2.3549174012188088, 0.021018449983754378},
    {"exponential_k_1_x_2", profile_t::exponential, 1.0, 2.0, 1.4423984338571902, 0.19470019576785122},
    {"exponential_k_1_x_8", profile_t::exponential, 1.0, 8.0, 2.2642411176571153, 0.09196986029286058},
    {"exponential_k_1_x_24", profile_t::exponential, 1.0, 24.0, 2.9004258632642723, 0.012446767091965986},
    {"exponential_k_2_x_2", profile_t::exponential, 2.0, 2.0, 1.4922882780912998, 0.23853225452974638},
    {"exponential_k_2_x_8", profile_t::exponential, 2.0, 8.0, 2.5901201952413, 0.11567661434411779},
    {"exponential_k_2_x_24", profile_t::exponential, 2.0, 24.0, 2.9998765863881833, 9.256306483608577e-05},
    {"exponential_k_16_x_2", profile_t::exponential, 16.0, 2.0, 1.499999999996362, 0.24999999996907718},
    {"exponential_k_16_x_8", profile_t::exponential, 16.0, 8.0, 2.943479617967635, 0.14138248349155758},
    {"exponential_k_16_x_24", profile_t::exponential, 16.0, 24.0, 3.0, 0.0},
};
INSTANTIATE_TEST_SUITE_P(reference, model_curves_saturating_ramp_reference_test_t, ValuesIn(reference_cases),
    test_name_generator_t<reference_case_t>{});

//
// properties of every member of the family
//

struct vector_t
{
    std::string_view name;
    saturating_ramp_params_t<float_t> params;

    friend auto operator<<(std::ostream& out, vector_t const& src) -> std::ostream& { return out << src.params; }
};

struct model_curves_saturating_ramp_vector_test_t : model_curves_saturating_ramp_test_t, WithParamInterface<vector_t>
{
    params_t const& params = GetParam().params;
    real_t const delta = params.limit - params.baseline;
    real_t const knee = delta / params.slope;

    sut_t const sut = sut_t::construct(params).value();
    complex_sut_t const complex_sut = complex_sut_t::construct(params).value();

    // multipliers of the knee, on both sides of it
    static constexpr real_t multipliers[] = {1e-6, 1e-3, 0.1, 0.5, 0.9, 1.0, 1.1, 2.0, 10.0, 1e3, 1e6};
};

TEST_P(model_curves_saturating_ramp_vector_test_t, starts_exactly_at_baseline)
{
    EXPECT_EQ(sut(real_t{0}), params.baseline);
}

TEST_P(model_curves_saturating_ramp_vector_test_t, starts_with_authored_slope)
{
    EXPECT_EQ(sut(jet_t{0, df}), (jet_t{params.baseline, params.slope * df}));
}

TEST_P(model_curves_saturating_ramp_vector_test_t, never_decreases)
{
    auto previous = sut(real_t{0});
    for (auto const multiplier : multipliers)
    {
        auto const value = sut(knee * multiplier);
        EXPECT_GE(value, previous) << "multiplier = " << multiplier;
        previous = value;
    }
}

TEST_P(model_curves_saturating_ramp_vector_test_t, never_exceeds_limit)
{
    for (auto const multiplier : multipliers)
    {
        EXPECT_LE(sut(knee * multiplier), params.limit) << "multiplier = " << multiplier;
    }
}

TEST_P(model_curves_saturating_ramp_vector_test_t, scalar_matches_jet_primal)
{
    for (auto const multiplier : multipliers)
    {
        auto const x = knee * multiplier;
        EXPECT_EQ(sut(x), sut(jet_t{x, df}).f) << "multiplier = " << multiplier;
    }
}

// compares slopes relative to the initial slope, which is the largest
TEST_P(model_curves_saturating_ramp_vector_test_t, derivative_matches_complex_step_of_value)
{
    for (auto const multiplier : multipliers)
    {
        auto const x = knee * multiplier;
        auto const expected = complex_step_derivative([&](auto z) { return complex_sut(z); }, x);
        EXPECT_NEAR(sut(jet_t{x, 1.0}).df / params.slope, expected / params.slope, tolerance)
            << "multiplier = " << multiplier;
    }
}

TEST_P(model_curves_saturating_ramp_vector_test_t, zero_tangent_propagates_zero_derivative)
{
    EXPECT_EQ(sut(jet_t{knee, 0.0}).df, 0.0);
}

// The evaluator changes form at the knee. Step a few representable values to either side, so rounding in the knee
// itself cannot put both samples on the same side.
TEST_P(model_curves_saturating_ramp_vector_test_t, value_is_continuous_across_knee)
{
    auto const step = 4 * std::numeric_limits<real_t>::epsilon() * knee;
    EXPECT_NEAR((sut(knee + step) - sut(knee - step)) / delta, 0.0, tolerance);
}

TEST_P(model_curves_saturating_ramp_vector_test_t, derivative_is_continuous_across_knee)
{
    auto const step = 4 * std::numeric_limits<real_t>::epsilon() * knee;
    auto const below = sut(jet_t{knee - step, 1.0}).df;
    auto const above = sut(jet_t{knee + step, 1.0}).df;
    EXPECT_NEAR((above - below) / params.slope, 0.0, tolerance);
}

TEST_P(model_curves_saturating_ramp_vector_test_t, smallest_positive_input_evaluates_finitely)
{
    auto const y = sut(jet_t{std::numeric_limits<real_t>::denorm_min(), df});
    EXPECT_TRUE(std::isfinite(y.f) && std::isfinite(y.df));
}

TEST_P(model_curves_saturating_ramp_vector_test_t, largest_input_evaluates_finitely)
{
    auto const y = sut(jet_t{max_input, df});
    EXPECT_TRUE(std::isfinite(y.f) && std::isfinite(y.df));
}

// Sharpness spans the authored range for each profile. The remaining rows put the knee near each end of the authored
// speeds, and make the rise small compared to the baseline.
vector_t const vectors[] = {
    {"arctan_k_min", {1.0, 1.5, 0.1, 0.125, profile_t::arctan}},
    {"arctan_k_1", {1.0, 1.5, 0.1, 1.0, profile_t::arctan}},
    {"arctan_k_max", {1.0, 1.5, 0.1, 16.0, profile_t::arctan}},
    {"tanh_k_min", {1.0, 1.5, 0.1, 0.125, profile_t::tanh}},
    {"tanh_k_1", {1.0, 1.5, 0.1, 1.0, profile_t::tanh}},
    {"tanh_k_max", {1.0, 1.5, 0.1, 16.0, profile_t::tanh}},
    {"exponential_k_min", {1.0, 1.5, 0.1, 0.125, profile_t::exponential}},
    {"exponential_k_1", {1.0, 1.5, 0.1, 1.0, profile_t::exponential}},
    {"exponential_k_max", {1.0, 1.5, 0.1, 16.0, profile_t::exponential}},

    {"no_baseline", {0.0, 1.0, 0.1, 2.0, profile_t::exponential}},
    {"knee_near_origin", {0.0, 1.0, 1000.0, 4.0, profile_t::tanh}},
    {"knee_beyond_domain", {0.0, 1000.0, 0.001, 4.0, profile_t::arctan}},
    {"small_rise", {1000.0 - 0.0625, 1000.0, 0.1, 2.0, profile_t::exponential}},
};
INSTANTIATE_TEST_SUITE_P(
    vectors, model_curves_saturating_ramp_vector_test_t, ValuesIn(vectors), test_name_generator_t<vector_t>{});

//
// range of z
//

// At this sharpness, z = t^k leaves the range of real_t while the input is still ordinary.
struct model_curves_saturating_ramp_range_test_t : model_curves_saturating_ramp_test_t, WithParamInterface<profile_t>
{
    static constexpr auto limit = real_t{2};
    static constexpr auto slope = real_t{0.5};

    sut_t const sut = sut_t::construct(
        params_t{.baseline = 0.0, .limit = limit, .slope = slope, .sharpness = 16.0, .profile = GetParam()})
                          .value();
};

TEST_P(model_curves_saturating_ramp_range_test_t, keeps_initial_ramp_when_z_underflows)
{
    EXPECT_EQ(sut(jet_t{1e-30, df}), (jet_t{slope * 1e-30, slope * df}));
}

TEST_P(model_curves_saturating_ramp_range_test_t, reaches_limit_when_z_overflows)
{
    EXPECT_EQ(sut(jet_t{1e30, df}), (jet_t{limit, 0.0}));
}

INSTANTIATE_TEST_SUITE_P(profiles, model_curves_saturating_ramp_range_test_t,
    Values(profile_t::arctan, profile_t::tanh, profile_t::exponential));

// Here slope/delta overflows, although slope*x/delta does not near the origin. delta is 2^-1070 and slope is 2^9, so
// the knee is at 2^-1079, below the smallest positive input.
struct model_curves_saturating_ramp_tiny_rise_test_t : model_curves_saturating_ramp_test_t,
                                                       WithParamInterface<profile_t>
{
    static constexpr auto rise = real_t{0x1p-1070};
    static constexpr auto slope = real_t{0x1p9};

    sut_t const sut = sut_t::construct(
        params_t{.baseline = 0.0, .limit = rise, .slope = slope, .sharpness = 1.0, .profile = GetParam()})
                          .value();
};

TEST_P(model_curves_saturating_ramp_tiny_rise_test_t, starts_at_baseline_with_authored_slope)
{
    EXPECT_EQ(sut(jet_t{0.0, df}), (jet_t{0.0, slope * df}));
}

TEST_P(model_curves_saturating_ramp_tiny_rise_test_t, reaches_limit)
{
    EXPECT_EQ(sut(jet_t{1.0, df}), (jet_t{rise, 0.0}));
}

INSTANTIATE_TEST_SUITE_P(profiles, model_curves_saturating_ramp_tiny_rise_test_t,
    Values(profile_t::arctan, profile_t::tanh, profile_t::exponential));

// The value depends only on slope*x and delta. Moving a power of 2 from x to the slope leaves it unchanged, even where
// slope/delta overflows.
struct model_curves_saturating_ramp_scale_test_t : model_curves_saturating_ramp_test_t, WithParamInterface<int>
{
    static constexpr auto x = real_t{1.5};

    static auto create(real_t slope) -> sut_t
    {
        return sut_t::construct(
            params_t{.baseline = 0.0, .limit = 0x1p-60, .slope = slope, .sharpness = 2.5, .profile = profile_t::tanh})
            .value();
    }
};

TEST_P(model_curves_saturating_ramp_scale_test_t, value_is_unchanged_by_moving_scale_from_input_to_slope)
{
    auto const expected = create(0x1p-60)(x);
    EXPECT_EQ(create(std::ldexp(0x1p-60, GetParam()))(std::ldexp(x, -GetParam())), expected);
}

// slope/delta is 2 to each of these powers, and the last one overflows
INSTANTIATE_TEST_SUITE_P(exponents, model_curves_saturating_ramp_scale_test_t, Values(-1010, 0, 1000, 1040));

//
// rawaccel parity
//

// RawAccel's Natural curve without an input offset is 1 + (limit - 1)*(1 - exp(-decay_rate*x/(limit - 1))).
TEST_F(model_curves_saturating_ramp_test_t, exponential_with_unit_sharpness_matches_rawaccel_natural)
{
    static constexpr auto limit = real_t{1.5};
    static constexpr auto decay_rate = real_t{0.1};
    static constexpr auto x = real_t{7};
    auto const sut = sut_t::construct(params_t{1.0, limit, decay_rate, 1.0, profile_t::exponential}).value();

    auto const expected = 1.0 + (limit - 1.0) * (1.0 - std::exp(-decay_rate * x / (limit - 1.0)));
    EXPECT_NEAR(sut(x), expected, tolerance);
}

//
// construction
//

struct saturating_ramp_admission_t
{
    char const* name;
    saturating_ramp_params_t<float_t> params;
};

struct model_curves_saturating_ramp_admission_test_t : TestWithParam<saturating_ramp_admission_t>
{
    using sut_t = saturating_ramp_t<float_t>;
};

TEST_P(model_curves_saturating_ramp_admission_test_t, constructs_curve_from_baseline)
{
    auto const& params = GetParam().params;
    auto const result = sut_t::construct(params);
    ASSERT_TRUE(result);
    EXPECT_EQ((*result)(0.0), params.baseline);
}

saturating_ramp_admission_t const saturating_ramp_admissions[] = {
    {"zero_baseline", {0.0, 1.0, 0.1, 1.0, profile_t::exponential}},
    {"smallest_rise", {1.0, 1.0 + std::numeric_limits<float_t>::epsilon(), 0.1, 1.0, profile_t::tanh}},
    {"smallest_slope", {1.0, 1.5, std::numeric_limits<float_t>::denorm_min(), 1.0, profile_t::arctan}},
    {"sharpness_below_authored_range", {1.0, 1.5, 0.1, 1e-3, profile_t::exponential}},
    {"sharpness_above_authored_range", {1.0, 1.5, 0.1, 1e3, profile_t::exponential}},
};
INSTANTIATE_TEST_SUITE_P(params, model_curves_saturating_ramp_admission_test_t, ValuesIn(saturating_ramp_admissions),
    test_name_generator_t<saturating_ramp_admission_t>{});

struct saturating_ramp_rejection_t
{
    char const* name;
    saturating_ramp_params_t<float_t> params;
    saturating_ramp_error_t error;
};

struct model_curves_saturating_ramp_rejection_test_t : Test, WithParamInterface<saturating_ramp_rejection_t>
{
    using sut_t = saturating_ramp_t<float_t>;
};

TEST_P(model_curves_saturating_ramp_rejection_test_t, reports_reason)
{
    auto const result = sut_t::construct(GetParam().params);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

auto saturating_ramp_rejections() -> std::vector<saturating_ramp_rejection_t>
{
    using limits_t = std::numeric_limits<float_t>;
    using enum saturating_ramp_error_t;
    auto constexpr nan = limits_t::quiet_NaN();
    auto constexpr inf = limits_t::infinity();
    auto constexpr denorm_min = limits_t::denorm_min();
    auto constexpr profile = profile_t::exponential;

    return {
        {"baseline_nan", {nan, 1.5, 0.1, 1.0, profile}, baseline_not_finite},
        {"baseline_infinity", {inf, 1.5, 0.1, 1.0, profile}, baseline_not_finite},
        {"baseline_smallest_negative", {-denorm_min, 1.5, 0.1, 1.0, profile}, baseline_negative},
        {"limit_nan", {1.0, nan, 0.1, 1.0, profile}, limit_not_finite},
        {"limit_infinity", {1.0, inf, 0.1, 1.0, profile}, limit_not_finite},
        {"limit_equals_baseline", {1.0, 1.0, 0.1, 1.0, profile}, limit_not_above_baseline},
        {"limit_below_baseline", {2.0, 1.0, 0.1, 1.0, profile}, limit_not_above_baseline},
        {"slope_nan", {1.0, 1.5, nan, 1.0, profile}, slope_not_finite},
        {"slope_infinity", {1.0, 1.5, inf, 1.0, profile}, slope_not_finite},
        {"slope_zero", {1.0, 1.5, 0.0, 1.0, profile}, slope_not_positive},
        {"slope_smallest_negative", {1.0, 1.5, -denorm_min, 1.0, profile}, slope_not_positive},
        {"sharpness_nan", {1.0, 1.5, 0.1, nan, profile}, sharpness_not_finite},
        {"sharpness_infinity", {1.0, 1.5, 0.1, inf, profile}, sharpness_not_finite},
        {"sharpness_zero", {1.0, 1.5, 0.1, 0.0, profile}, sharpness_not_positive},
        {"profile_after_last", {1.0, 1.5, 0.1, 1.0, static_cast<profile_t>(3)}, profile_invalid},
        {"profile_before_first", {1.0, 1.5, 0.1, 1.0, static_cast<profile_t>(-1)}, profile_invalid},
    };
}
INSTANTIATE_TEST_SUITE_P(params, model_curves_saturating_ramp_rejection_test_t, ValuesIn(saturating_ramp_rejections()),
    test_name_generator_t<saturating_ramp_rejection_t>{});

//
// domain and critical points
//

struct model_curves_saturating_ramp_default_test_t : model_curves_saturating_ramp_test_t
{
    sut_t const sut = sut_t::construct(to_params<real_t>(saturating_ramp_config_t{})).value();
};

TEST_F(model_curves_saturating_ramp_default_test_t, input_domain_starts_at_zero)
{
    EXPECT_EQ(sut.input_domain().first(), 0.0);
}

TEST_F(model_curves_saturating_ramp_default_test_t, input_domain_ends_at_largest_finite_value)
{
    EXPECT_EQ(sut.input_domain().last(), max_input);
}

TEST_F(model_curves_saturating_ramp_default_test_t, has_no_interior_critical_points)
{
    EXPECT_TRUE(sut.critical_points().empty());
}

//
// adapter
//

TEST_F(model_curves_saturating_ramp_test_t, to_params_is_passthrough)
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
