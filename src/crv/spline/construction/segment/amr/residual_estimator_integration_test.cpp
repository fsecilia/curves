// SPDX-License-Identifier: MIT

/// \file
/// \brief drives Hermite-shaped gain errors just over tolerance through the production residual estimator
/// \copyright Copyright (C) 2026 Frank Secilia

#include "residual_estimator.hpp"
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <cmath>

namespace crv::spline {
namespace {

struct hermite_peak_case_t
{
    char const* name;
    float_t left;
    float_t width;
};

struct spline_residual_estimator_hermite_peak_test_t : TestWithParam<hermite_peak_case_t>
{
    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;

    // the nodes read at least 98.09% of this shape's peak, so a peak 2% over tolerance must be detected
    static constexpr auto peak_error = scalar_t{1.02} * policy_t::spline_gain_tolerance;

    // leading term of the Hermite gain error on [left, left + width], scaled to peak at peak_error
    //
    // With t = (x - left)/width and r = left/width, the term is proportional to t^2 (1 - t)^2/(r + t). Its derivative
    // vanishes inside the segment where 3t^2 + (4r - 1)t - 2r = 0.
    struct target_t
    {
        scalar_t left;
        scalar_t width;

        auto shape(scalar_t t) const noexcept -> scalar_t
        {
            auto const bump = t * (1 - t);
            return bump == 0 ? scalar_t{0} : bump * bump / (left / width + t);
        }

        auto peak_position() const noexcept -> scalar_t
        {
            auto const r = left / width;
            auto const b = 4 * r - 1;
            return (std::sqrt(b * b + 24 * r) - b) / 6;
        }

        auto gain(scalar_t x) const noexcept -> scalar_t
        {
            return peak_error * shape((x - left) / width) / shape(peak_position());
        }
    };

    struct zero_approximant_t
    {
        auto operator()(x_t) const noexcept -> scalar_t { return 0; }
    };

    policy_t::residual_estimator_t const sut{};
};

TEST_P(spline_residual_estimator_hermite_peak_test_t, detects_peak_just_over_tolerance)
{
    auto const& [name, left, width] = GetParam();
    auto const target = target_t{.left = left, .width = width};

    auto const residual = sut(target, zero_approximant_t{}, to_fixed<x_t>(left), to_fixed<x_t>(left + width / 2),
        to_fixed<x_t>(left + width));

    EXPECT_GT(residual.metric_error, policy_t::spline_gain_tolerance);
}

hermite_peak_case_t const hermite_peak_cases[] = {
    // the peak is at t = 1/3
    {"at_origin", 0.0, 1.0},

    // the peak falls between nodes, near the least favorable left/width for 9 even nodes
    {"near_origin", 0.796875, 1.0},

    // the peak approaches the center
    {"far_from_origin", 64.0, 1.0},
};
INSTANTIATE_TEST_SUITE_P(segments, spline_residual_estimator_hermite_peak_test_t, ValuesIn(hermite_peak_cases),
    test_name_generator_t<hermite_peak_case_t>{});

} // namespace
} // namespace crv::spline
