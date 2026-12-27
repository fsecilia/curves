// SPDX-License-Identifier: MIT

/// \file
/// \brief composes the onset fade with real offsets, input scaling, and curves
/// \copyright Copyright (C) 2026 Frank Secilia

#include "onset_fade_curve.hpp"
#include <crv/model/curves/power_law.hpp>
#include <crv/model/curves/synchronous.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/model/shaping/domain_warp_curve.hpp>
#include <crv/model/shaping/input_affine_curve.hpp>
#include <crv/model/shaping/transforms/domain_warp.hpp>
#include <crv/model/shaping/transforms/input_affine.hpp>
#include <crv/model/shaping/transforms/onset_fade.hpp>
#include <crv/model/shaping/transitions/nast.hpp>
#include <crv/model/shaping/transitions/smoothstep.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::shaping {
namespace {

struct onset_fade_curve_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using fade_t = transforms::onset_fade_t<scalar_t>;
    using input_affine_t = transforms::input_affine_t<scalar_t>;
    using power_law_t = model::curves::power_law_t;
    using synchronous_t = model::curves::synchronous_t;

    template <typename transition_t, typename curve_t>
    using literal_t = domain_warp_curve_t<transforms::domain_warp_t<scalar_t, transition_t>,
        input_affine_curve_t<input_affine_t, curve_t>>;

    static constexpr auto domain_end = scalar_t{256};

    static auto above(scalar_t x) -> scalar_t { return std::nextafter(x, std::numeric_limits<scalar_t>::max()); }

    // starts vertically at its origin
    static auto steep_curve() -> power_law_t::evaluator_t<scalar_t>
    {
        return power_law_t::evaluator_t<scalar_t>{power_law_t::params_t<scalar_t>{.unit_speed = 10.0, .power = 0.1}};
    }

    template <typename transition_t, typename curve_t>
    static auto offset(curve_t curve, scalar_t begin, scalar_t width, scalar_t scale = 1.0)
        -> literal_t<transition_t, curve_t>
    {
        return {transforms::domain_warp_t<scalar_t, transition_t>::construct(begin, width, {}).value(),
            {input_affine_t::construct(scale, 0.0).value(), std::move(curve)}};
    }

    // validation goes outside the fade, where it sees the physical input and does not hide evaluate_log()
    template <typename literal_curve_t> static auto fade(literal_curve_t literal, scalar_t begin)
    {
        return curve_evaluator_t{onset_fade_curve_t<fade_t, literal_curve_t>{
            fade_t::construct(begin, domain_end).value(), std::move(literal)}};
    }
};

// --------------------------------------------------------------------------------------------------------------------
// steep onset
// --------------------------------------------------------------------------------------------------------------------

struct onset_fade_steep_onset_integration_test_t : onset_fade_curve_integration_test_t
{
    static constexpr auto begin = scalar_t{1};
    static constexpr auto end = begin + fade_t::max_width;

    literal_t<transitions::smoothstep_t, power_law_t::evaluator_t<scalar_t>> const literal
        = offset<transitions::smoothstep_t>(steep_curve(), begin, 0.0);
    curve_evaluator_t<
        onset_fade_curve_t<fade_t, literal_t<transitions::smoothstep_t, power_law_t::evaluator_t<scalar_t>>>> const sut
        = fade(literal, begin);
};

TEST_F(onset_fade_steep_onset_integration_test_t, holds_with_zero_slope_at_begin)
{
    EXPECT_EQ(sut(jet_t{begin, 1.0}), (jet_t{0.0, 0.0}));
}

TEST_F(onset_fade_steep_onset_integration_test_t, flattens_vertical_slope_after_begin)
{
    ASSERT_GT(literal(jet_t{above(begin), 1.0}).df, 1e10);
    EXPECT_LT(sut(jet_t{above(begin), 1.0}).df, 1e-10);
}

TEST_F(onset_fade_steep_onset_integration_test_t, does_not_decrease)
{
    auto previous = sut(begin);
    auto decreased = false;
    for (auto step = int_t{1}; step <= 1024; ++step)
    {
        auto const current = sut(begin + fade_t::max_width * static_cast<scalar_t>(step) / 1024);
        decreased = decreased || current < previous;
        previous = current;
    }
    EXPECT_FALSE(decreased);
}

TEST_F(onset_fade_steep_onset_integration_test_t, resumes_literal_curve_at_end)
{
    EXPECT_EQ(sut(jet_t{end, 1.0}), literal(jet_t{end, 1.0}));
}

// --------------------------------------------------------------------------------------------------------------------
// composition
// --------------------------------------------------------------------------------------------------------------------

// Extrapolation continues from the value and slope at the domain end, so the fade must not change either. The last case
// leaves a single representable step for the whole fade.
struct onset_fade_domain_end_integration_test_t : onset_fade_curve_integration_test_t, WithParamInterface<float_t>
{};

TEST_P(onset_fade_domain_end_integration_test_t, keeps_literal_value_and_slope)
{
    auto const literal = offset<transitions::smoothstep_t>(steep_curve(), GetParam(), 0.0);
    auto const input = jet_t{domain_end, 1.0};
    EXPECT_EQ(fade(literal, GetParam())(input), literal(input));
}

INSTANTIATE_TEST_SUITE_P(offsets, onset_fade_domain_end_integration_test_t,
    Values(255.0, 256.0 - 0x1p-9, 256.0 - 0x1p-10, 0x1.fffffffffffffp7));

// The input scale moves the cusp to 0.001 past the offset, about half way through the fade.
TEST_F(onset_fade_curve_integration_test_t, keeps_scaled_cusp_inside_support)
{
    auto config = synchronous_t::config_t{};
    config.sync_speed.value(0.5);
    auto const curve = synchronous_t::evaluator_t<scalar_t>{model::curves::to_params<scalar_t>(config)};
    auto const sut = fade(offset<transitions::smoothstep_t>(curve, 1.0, 0.0, 500.0), 1.0);
    EXPECT_THAT(sut.critical_points(), ElementsAre(1.0, 1.0 + fade_t::max_width, 1.0, DoubleNear(1.001, 1e-15)));
}

// just past the offset, this release produces coordinates that only their logarithms can represent
TEST_F(onset_fade_curve_integration_test_t, composes_nast_release_through_logarithm)
{
    auto const sut = fade(offset<transitions::nast_t>(steep_curve(), 1.0, 1.0), 1.0);
    EXPECT_TRUE(std::isfinite(sut(jet_t{1.0 + 0x1p-20, 1.0}).df));
}

TEST_F(onset_fade_curve_integration_test_t, reports_invalid_input_at_physical_coordinate)
{
    auto const sut = fade(offset<transitions::smoothstep_t>(steep_curve(), 1.0, 0.0), 1.0);
    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;
    EXPECT_THAT([&] { static_cast<void>(sut(jet_t{1.001, std::numeric_limits<scalar_t>::infinity()})); },
        Throws<curve_evaluation_exception_t<scalar_t>>(
            Property(&curve_evaluation_exception_t<scalar_t>::diagnostic, Field(&diagnostic_t::coordinate, 1.001))));
}

} // namespace
} // namespace crv::shaping
