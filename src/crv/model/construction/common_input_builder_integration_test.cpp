// SPDX-License-Identifier: MIT

/// \file
/// \brief scales the input of every curve, including those that no config can select yet
/// \copyright Copyright (C) 2026 Frank Secilia

#include "common_input_builder.hpp"
#include <crv/curves/expm1/expm1.hpp>
#include <crv/curves/log_normal/log_normal.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/curves/reversed_hyperbola/reversed_hyperbola.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp.hpp>
#include <crv/curves/smooth_gain/smooth_gain.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/nast.hpp>
#include <cmath>
#include <limits>

namespace crv::model::construction {
namespace {

// Each case authors a curve that is material at an input of 0.37.

struct power_law_case_t
{
    using curve_t = curves::power_law_t<float_t>;
    static auto create() -> curve_t { return curve_t::construct({.unit_speed = 1.0, .power = 0.1}).value(); }
};

struct synchronous_case_t
{
    using curve_t = curves::synchronous_t<float_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.motivity = 1.5, .gamma = 1.0, .smooth = 0.5, .sync_speed = 0.5}).value();
    }
};

struct log_normal_case_t
{
    using curve_t = curves::log_normal_t<float_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.baseline = 0.5, .limit = 1.5, .mu = -1.0, .sigma = 0.5}).value();
    }
};

struct smooth_gain_case_t
{
    using curve_t = curves::smooth_gain_t<float_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.g_t = 0.5, .g_f = 1.5, .v_50 = 0.5, .elasticity = 1.0}).value();
    }
};

struct expm1_case_t
{
    using curve_t = curves::expm1_t<float_t>;
    static auto create() -> curve_t { return curve_t::construct({.speed_scale = 4.0}).value(); }
};

struct reversed_hyperbola_case_t
{
    using curve_t = curves::reversed_hyperbola_t<float_t>;
    static auto create() -> curve_t { return curve_t::construct({.pole_speed = 4.0, .numerator = 3.0}).value(); }
};

struct saturating_ramp_case_t
{
    using curve_t = curves::saturating_ramp_t<float_t>;
    static auto create() -> curve_t
    {
        return curve_t::construct({.baseline = 1.0,
                                      .limit = 1.5,
                                      .slope = 1.0,
                                      .sharpness = 1.0,
                                      .profile = curves::saturating_ramp_profile_t::exponential})
            .value();
    }
};

template <typename case_t> struct common_input_builder_integration_test_t : Test
{
    using curve_t = case_t::curve_t;
    using scalar_t = curve_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using sut_t = common_input_builder_t<scalar_t>;
    using shaped_curve_t = sut_t::template shaped_curve_t<curve_t>;

    // a warp that releases through logarithms can compose over the result
    using warp_t = shaping::transforms::domain_warp_t<scalar_t, transitions::nast_t>;
    static_assert(warp_t::template supports<shaped_curve_t>);

    static constexpr auto min_scale = float_param_t::value_t{1.0 / soft_limit};
    static constexpr auto max_scale = float_param_t::value_t{soft_limit};
    static constexpr auto curve_input = scalar_t{0.37};
    static constexpr auto tolerance = scalar_t{1e-13};

    curve_t const curve = case_t::create();

    auto build(scalar_t scale) const -> shaped_curve_t
    {
        auto config = common_curve_config_t{};
        config.scale.input.value(scale);
        return sut_t{}(curve, config).value();
    }

    // evaluates at the physical input that the scale maps to the curve input
    auto expect_chain_rule(scalar_t scale) const -> void
    {
        auto const expected = curve(jet_t{curve_input, 1});
        auto const actual = build(scale)(jet_t{curve_input / scale, 1});
        EXPECT_NEAR(actual.f, expected.f, tolerance);
        EXPECT_NEAR(actual.df / scale, expected.df, tolerance);
    }

    auto expect_logarithm_matches_linear_input(scalar_t scale) const -> void
    {
        auto const expected = curve(jet_t{curve_input, 1});
        auto const input = curve_input / scale;
        auto const actual = build(scale).evaluate_log(jet_t{std::log(input), 1 / input});
        EXPECT_NEAR(actual.f, expected.f, tolerance);
        EXPECT_NEAR(actual.df / scale, expected.df, tolerance);
    }
};

using cases_t = Types<power_law_case_t, synchronous_case_t, log_normal_case_t, smooth_gain_case_t, expm1_case_t,
    reversed_hyperbola_case_t, saturating_ramp_case_t>;
TYPED_TEST_SUITE(common_input_builder_integration_test_t, cases_t);

TYPED_TEST(common_input_builder_integration_test_t, default_scale_preserves_jet_exactly)
{
    using jet_t = TestFixture::jet_t;
    auto const input = jet_t{this->curve_input, 1.3};
    EXPECT_EQ(this->build(1)(input), this->curve(input));
}

TYPED_TEST(common_input_builder_integration_test_t, default_scale_preserves_domain_exactly)
{
    EXPECT_EQ(this->build(1).input_domain(), this->curve.input_domain());
}

TYPED_TEST(common_input_builder_integration_test_t, least_scale_follows_chain_rule)
{
    this->expect_chain_rule(this->min_scale);
}

TYPED_TEST(common_input_builder_integration_test_t, greatest_scale_follows_chain_rule)
{
    this->expect_chain_rule(this->max_scale);
}

TYPED_TEST(common_input_builder_integration_test_t, logarithm_matches_linear_input_at_least_scale)
{
    this->expect_logarithm_matches_linear_input(this->min_scale);
}

TYPED_TEST(common_input_builder_integration_test_t, logarithm_matches_linear_input_at_greatest_scale)
{
    this->expect_logarithm_matches_linear_input(this->max_scale);
}

TYPED_TEST(common_input_builder_integration_test_t, logarithm_reaches_origin_past_smallest_representable_input)
{
    using scalar_t = TestFixture::scalar_t;
    auto const lowest = std::numeric_limits<scalar_t>::lowest();
    EXPECT_NEAR(this->build(this->max_scale).evaluate_log(lowest), this->curve(scalar_t{0}), this->tolerance);
}

} // namespace
} // namespace crv::model::construction
