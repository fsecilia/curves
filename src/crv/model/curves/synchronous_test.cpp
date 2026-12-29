// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "synchronous.hpp"
#include <crv/model/curves/test.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <complex>
#include <limits>
#include <vector>

namespace crv::model::curves {

template <std::floating_point real_t>
auto operator<<(std::ostream& out, synchronous_params_t<real_t> const& src) -> std::ostream&
{
    return out << "{motivity = " << src.motivity << ", gamma = " << src.gamma << ", smooth = " << src.smooth
               << ", sync_speed = " << src.sync_speed << "}";
}

namespace {

using real_t = float_t;
using params_t = synchronous_params_t<real_t>;
using sut_t = synchronous_t<real_t>;
using complex_sut_t = synchronous_t<std::complex<real_t>>;

constexpr auto df = real_t{1.3};

// common param type for multiple tests
struct vector_t
{
    std::string_view name;
    params_t params;

    friend auto operator<<(std::ostream& out, vector_t const& src) -> std::ostream&
    {
        return out << "{.params = " << src.params << "}";
    }
};

struct model_curves_synchronous_vector_test_t : TestWithParam<vector_t>
{
    params_t const& params = GetParam().params;

    sut_t const eval = sut_t::construct(params).value();

    real_t const p = params.sync_speed;
    real_t const g = params.gamma;
};

// sweep table for multiple tests
//
// These values sweep the parameter space and a range of x on both sides of the cusp. The nonholomorphic neighborhood of
// the cusp is skipped. The sweeps are based on the config constraints: m in [1,1e3], g in [1e-3,1e3], smooth in
// [1/16,1], p in [1e-3,1e3].
vector_t const sweep_vectors[] = {
    // motivity sweep
    {"m1_5", {1.5, 2.0, 0.5, 5.0}},
    {"m10", {10.0, 2.0, 0.5, 5.0}},
    {"m100", {100.0, 2.0, 0.5, 5.0}},
    {"m1000", {1000.0, 2.0, 0.5, 5.0}},

    // gamma sweep
    {"g0_5", {10.0, 0.5, 0.5, 5.0}},
    {"g1", {10.0, 1.0, 0.5, 5.0}},
    {"g3", {10.0, 3.0, 0.5, 5.0}},
    {"g10", {10.0, 10.0, 0.5, 5.0}},

    // smooth sweep
    {"k1", {10.0, 2.0, 1.0, 5.0}},
    {"k0_5", {10.0, 2.0, 0.5, 5.0}},
    {"k0_25", {10.0, 2.0, 0.25, 5.0}},
    {"k0_125", {10.0, 2.0, 0.125, 5.0}},
    {"k0_0625", {10.0, 2.0, 0.0625, 5.0}}, // k = 8, the floor

    // sync speed sweep
    {"p0_5", {10.0, 2.0, 0.5, 0.5}},
    {"p50", {10.0, 2.0, 0.5, 50.0}},

    // combined extremes
    {"hi_all", {1000.0, 10.0, 0.0625, 50.0}},
    {"lo_all", {1.5, 0.5, 1.0, 0.5}},
};

//
// cusp
//

// At the cusp the curve is exactly the power law (x/p)^g, so at x = p:
//
//    f(p)    = 1
//    f'(p)   = g/p
//
struct model_curves_synchronous_cusp_test_t : model_curves_synchronous_vector_test_t
{
    static constexpr auto tolerance = 1e-12;
};

TEST_P(model_curves_synchronous_cusp_test_t, value_is_one)
{
    EXPECT_NEAR(1.0, eval(p), tolerance);
}

TEST_P(model_curves_synchronous_cusp_test_t, first_derivative)
{
    auto const y = eval(jet_t{p, df});
    EXPECT_NEAR(1.0, y.f, tolerance);
    EXPECT_LT(rel_error(y.df, df * (g / p)), tolerance);
}

TEST_P(model_curves_synchronous_cusp_test_t, zero_tangent_propagates_zero_velocity)
{
    auto const y = eval(jet_t{p, 0.0});
    EXPECT_NEAR(1.0, y.f, tolerance);
    EXPECT_EQ(0.0, y.df);
}

vector_t const cusp_params[] = {
    {"g3_p5", {2.0, 3.0, 0.5, 5.0}},
    {"g2_5_p2_75", {100.0, 2.5, 0.5, 2.75}},
    {"g10_p50", {1.5, 10.0, 0.5, 50.0}},
    {"g2_p0_5", {1000.0, 2.0, 0.5, 0.5}},
};
INSTANTIATE_TEST_SUITE_P(
    cusp, model_curves_synchronous_cusp_test_t, ValuesIn(cusp_params), test_name_generator_t<vector_t>{});

//
// origin
//

// below x_origin_limit_threshold the curve has saturated to its floor: f = 1/m, not NaN, and every derivative is zero
struct model_curves_synchronous_origin_test_t : Test
{
    sut_t const eval = sut_t::construct(params_t{2.0, 3.0, 0.5, 5.0}).value();

    real_t const x = sut_t::calc_x_origin_limit_threshold();
    static constexpr auto tolerance = 1e-15;
};

TEST_F(model_curves_synchronous_origin_test_t, literal_zero_scalar_input)
{
    auto const y = eval(0.0);
    EXPECT_NEAR(1.0 / 2.0, y, tolerance);
}

TEST_F(model_curves_synchronous_origin_test_t, literal_zero_jet_input)
{
    auto const y = eval(jet_t{0.0, df});
    EXPECT_NEAR(1.0 / 2.0, y.f, tolerance);
    EXPECT_EQ(0.0, y.df);
}

TEST_F(model_curves_synchronous_origin_test_t, at_origin_threshold_scalar_value_is_floor)
{
    EXPECT_NEAR(1.0 / 2.0, eval(x), tolerance);
}

TEST_F(model_curves_synchronous_origin_test_t, at_origin_threshold_jet_value_is_floor)
{
    auto const y = eval(jet_t{x, df});
    EXPECT_NEAR(1.0 / 2.0, y.f, tolerance);
    EXPECT_EQ(0.0, y.df);
}

TEST_F(model_curves_synchronous_origin_test_t, domain_contains_lowest_finite_input)
{
    EXPECT_TRUE(eval.input_domain().contains(std::numeric_limits<real_t>::lowest()));
}

TEST_F(model_curves_synchronous_origin_test_t, domain_contains_largest_finite_input)
{
    EXPECT_TRUE(eval.input_domain().contains(std::numeric_limits<real_t>::max()));
}

TEST_F(model_curves_synchronous_origin_test_t, lowest_finite_scalar_input_evaluates_finitely)
{
    EXPECT_TRUE(std::isfinite(eval(std::numeric_limits<real_t>::lowest())));
}

TEST_F(model_curves_synchronous_origin_test_t, largest_finite_scalar_input_evaluates_finitely)
{
    EXPECT_TRUE(std::isfinite(eval(std::numeric_limits<real_t>::max())));
}

//
// unit motivity
//

struct model_curves_synchronous_unit_motivity_test_t : Test
{
    sut_t const eval = sut_t::construct(params_t{1.0, 3.0, 0.5, 5.0}).value();
};

TEST_F(model_curves_synchronous_unit_motivity_test_t, value_is_constant_one)
{
    EXPECT_EQ(eval(7.0), 1.0);
}

TEST_F(model_curves_synchronous_unit_motivity_test_t, jet_derivative_is_zero)
{
    EXPECT_EQ(eval(jet_t{7.0, df}), (jet_t{1.0, 0.0}));
}

//
// complex-step derivative
//

// each derivative order is differentiated by complex-step and compared to the next order down
struct model_curves_synchronous_consistency_test_t : model_curves_synchronous_vector_test_t
{
    complex_sut_t const ceval = complex_sut_t::construct(params).value();

    // multipliers of p giving x on both sides of the cusp
    //
    // The closest are still outside the |u| <= threshold_u window for the swept parameters, and the loop guards the
    // window explicitly.
    static constexpr real_t multipliers[] = {0.05, 0.2, 0.5, 0.7, 0.95, 1.05, 1.5, 3.0, 30.0, 1e6};

    // complex-step is machine-precision in principle, but f''' carries a 1/x^3 conversion and three-term cancellation,
    // so allow headroom while still being tighter than approximation error.
    static constexpr auto tolerance = 1e-7;

    // skip x within this log-distance of the cusp; that region has a dedicated test
    static constexpr auto cusp_skip = 1e-2;

    // returns true when definitely outside the neigorhood of the cusp
    auto on_smooth_branch(real_t x) const noexcept -> bool
    {
        using std::log;
        return abs(log(x) - log(p)) > cusp_skip;
    }
};

TEST_P(model_curves_synchronous_consistency_test_t, first_derivative_matches_complex_step_of_value)
{
    for (auto const multiplier : multipliers)
    {
        auto const x = p * multiplier;
        if (!on_smooth_branch(x)) continue;
        auto const expected = df * complex_step_derivative([&](auto z) { return ceval(z); }, x);
        EXPECT_LT(rel_error(eval(jet_t{x, df}).df, expected), tolerance);
    }
}

INSTANTIATE_TEST_SUITE_P(consistency, model_curves_synchronous_consistency_test_t, ValuesIn(sweep_vectors),
    test_name_generator_t<vector_t>{});

//
// cusp-branch seam
//

// This tests that the power-law region is as narrow as precision allows. The cusp branch fires on |u| <= threshold_u
// and returns the power law (x/p)^g instead of the tanh form. If that threshold is too wide, the power law replaces
// real tanh curvature, producing a seam where the branches meet. The discontinuity shows up under zoom and stalls the
// inverse bisection. These tests guard that. At a correct threshold the two branches agree to ~eps at the seam, so
// there is no kink.
struct model_curves_synchronous_seam_test_t : model_curves_synchronous_vector_test_t
{};

// black-box
//
// This tests that there is no curvature spike at the cusp. Sample f and f' on a tight grid straddling x=p and check the
// discrete second difference stays bounded. A branch seam shows up as a localized jump.
TEST_P(model_curves_synchronous_seam_test_t, no_kink_across_the_cusp)
{
    // step in log-x; samples are uniform in u
    auto const h = 1e-6;

    // sample f', the order-1 tangent, across the seam; f' is where a value-level power-law seam first becomes visible
    auto const sample_d1 = [&](real_t k) { return eval(jet_t{p * std::exp(k * h), 1.0}).df; };

    // discrete third difference of f' over consecutive steps
    //
    // For a smooth function this is O(h) and tiny. A seam makes one of these blow up relative to its neighbors.
    auto prev_second_diff = sample_d1(-1) - 2.0 * sample_d1(0) + sample_d1(1);
    for (int k = -20; k <= 20; ++k)
    {
        auto const second_diff = sample_d1(k - 1) - 2.0 * sample_d1(k) + sample_d1(k + 1);

        // Neighboring second differences of a smooth sampling vary slowly. Allow a generous factor before flagging.
        // A real seam produces a spike orders of magnitude above this.
        auto const scale = std::max({std::abs(second_diff), std::abs(prev_second_diff), 1e-12});
        EXPECT_LT(std::abs(second_diff - prev_second_diff) / scale, 10.0);
        prev_second_diff = second_diff;
    }
}

// white-box
//
// At the branch boundary the smooth form must equal the power law to ~eps. Reconstruct the seam location from the same
// closed form threshold_u uses, sample the evaluator just outside the cusp window, and confirm f there matches (x/p)^g.
TEST_P(model_curves_synchronous_seam_test_t, smooth_branch_matches_power_law_at_seam)
{
    using std::exp;
    using std::log;
    using std::pow;

    auto const m = static_cast<real_t>(params.motivity);
    auto const g = static_cast<real_t>(params.gamma);
    auto const M = log(m);
    auto const G = g / M;

    auto const threshold_u = eval.calc_u_cusp_threshold();

    // step just outside the window on the smooth branch, then compare to the power law.
    auto const u = 1.01 * threshold_u;
    auto const x = p * exp(u / G); // u = G*(log x - log p) > 0

    auto const f_eval = eval(x); // smooth branch
    auto const f_power = pow(x / p, g);

    // divergence is still ~eps-scale just outside the eps-window
    EXPECT_LT(rel_error(f_eval, f_power), 1e-10);
}

INSTANTIATE_TEST_SUITE_P(
    seam, model_curves_synchronous_seam_test_t, ValuesIn(sweep_vectors), test_name_generator_t<vector_t>{});

//
// critical points
//

// The cusp is at the sync speed, raw and unquantized.
struct model_curves_synchronous_critical_points_test_t : Test
{
    static constexpr auto sync_speed = 5.0;
    sut_t const eval = sut_t::construct(params_t{2.0, 3.0, 0.5, sync_speed}).value();
};

TEST_F(model_curves_synchronous_critical_points_test_t, smooth_limits_leave_only_cusp)
{
    EXPECT_EQ(std::vector<real_t>{sync_speed}, eval.critical_points());
}

//
// adapter
//

TEST(model_curves_synchronous_test, to_params_is_passthrough)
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

//
// construction
//

struct synchronous_admission_t
{
    char const* name;
    synchronous_params_t<float_t> params;
};

struct model_curves_synchronous_admission_test_t : TestWithParam<synchronous_admission_t>
{
    using sut_t = synchronous_t<float_t>;
};

// the curve passes through 1 at the sync speed, including at unit motivity
TEST_P(model_curves_synchronous_admission_test_t, constructs_curve_through_sync_speed)
{
    auto const& params = GetParam().params;
    auto const result = sut_t::construct(params);
    ASSERT_TRUE(result);
    EXPECT_EQ((*result)(params.sync_speed), 1.0);
}

synchronous_admission_t const synchronous_admissions[] = {
    {"unit_motivity", {1.0, 1.0, 0.5, 5.0}},
    {"smallest_nonunit_motivity", {1.0 + std::numeric_limits<float_t>::epsilon(), 1000.0, 0.0625, 5.0}},
    {"largest_motivity", {std::numeric_limits<float_t>::max(), 1.0, 0.5, 5.0}},
    {"smallest_gamma", {1.5, std::numeric_limits<float_t>::denorm_min(), 0.5, 5.0}},
    {"smooth_beyond_authored_range", {1.5, 1.0, 1000.0, 5.0}},
    {"tiny_sync_speed", {1.5, 1.0, 0.5, 1e-100}},
    {"largest_sync_speed", {1.5, 1.0, 0.5, std::numeric_limits<float_t>::max()}},
};
INSTANTIATE_TEST_SUITE_P(params, model_curves_synchronous_admission_test_t, ValuesIn(synchronous_admissions),
    test_name_generator_t<synchronous_admission_t>{});

struct synchronous_rejection_t
{
    char const* name;
    synchronous_params_t<float_t> params;
    synchronous_error_t error;
};

struct model_curves_synchronous_rejection_test_t : Test, WithParamInterface<synchronous_rejection_t>
{
    using sut_t = synchronous_t<float_t>;
};

TEST_P(model_curves_synchronous_rejection_test_t, reports_reason)
{
    auto const result = sut_t::construct(GetParam().params);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

auto synchronous_rejections() -> std::vector<synchronous_rejection_t>
{
    using limits_t = std::numeric_limits<float_t>;
    using enum synchronous_error_t;
    auto constexpr nan = limits_t::quiet_NaN();
    auto constexpr inf = limits_t::infinity();
    auto constexpr max = limits_t::max();
    auto constexpr denorm_min = limits_t::denorm_min();

    return {
        {"motivity_nan", {nan, 1.0, 0.5, 5.0}, motivity_not_finite},
        {"motivity_infinity", {inf, 1.0, 0.5, 5.0}, motivity_not_finite},
        {"motivity_just_below_one", {std::nextafter(1.0, 0.0), 1.0, 0.5, 5.0}, motivity_below_one},
        {"gamma_nan", {1.5, nan, 0.5, 5.0}, gamma_not_finite},
        {"gamma_infinity", {1.5, inf, 0.5, 5.0}, gamma_not_finite},
        {"gamma_zero", {1.5, 0.0, 0.5, 5.0}, gamma_not_positive},
        {"smooth_nan", {1.5, 1.0, nan, 5.0}, smooth_not_finite},
        {"smooth_infinity", {1.5, 1.0, inf, 5.0}, smooth_not_finite},
        {"smooth_zero", {1.5, 1.0, 0.0, 5.0}, smooth_not_positive},
        {"sync_speed_nan", {1.5, 1.0, 0.5, nan}, sync_speed_not_finite},
        {"sync_speed_infinity", {1.5, 1.0, 0.5, inf}, sync_speed_not_finite},
        {"sync_speed_zero", {1.5, 1.0, 0.5, 0.0}, sync_speed_not_positive},
        {"sync_speed_smallest_negative", {1.5, 1.0, 0.5, -denorm_min}, sync_speed_not_positive},
        {"gain_overflows", {1.0 + limits_t::epsilon(), max, 0.5, 5.0}, derived_parameter_not_finite},
        {"exponent_overflows", {1.5, 1.0, denorm_min, 5.0}, derived_parameter_not_finite},
        {"reciprocal_exponent_overflows", {1.5, 1.0, max, 5.0}, derived_parameter_not_finite},
    };
}
INSTANTIATE_TEST_SUITE_P(params, model_curves_synchronous_rejection_test_t, ValuesIn(synchronous_rejections()),
    test_name_generator_t<synchronous_rejection_t>{});

TEST(model_curves_synchronous_test, complex_construction_reports_reason)
{
    auto const result = complex_sut_t::construct(params_t{0.5, 1.0, 0.5, 5.0});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), synchronous_error_t::motivity_below_one);
}

} // namespace
} // namespace crv::model::curves
