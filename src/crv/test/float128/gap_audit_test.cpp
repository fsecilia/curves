// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/quadrature/construction/evaluation_noise_allowance.hpp>
#include <crv/quadrature/construction/gap_audit.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/test/test.hpp>

namespace crv::quadrature::construction {
namespace {

struct float128_gap_audit_test_t : Test
{
    using scalar_t = float128_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using sample_t = construction::sample_t<scalar_t>;

    static constexpr auto delta = scalar_t{0x1p-80};

    struct model_t
    {
        constexpr auto operator()(scalar_t x) const noexcept -> std::expected<scalar_t, interpolant_error_t>
        {
            return 1 + delta * x;
        }
    };

    struct integral_t
    {
        bool feature = false;

        constexpr auto evaluate_integrand(scalar_t x) const noexcept -> scalar_t
        {
            // A monotone perturbation confined to [1, 3], zero at both observed bounds.
            auto const variation
                = feature && scalar_t{1} < x && x < scalar_t{3} ? (1 - abs(x - 2)) * delta / 2 : scalar_t{0};
            return 1 + delta * x + variation;
        }
    };
    integral_t integral;

    struct audited_model_t
    {
        model_t model;
        samples_t<scalar_t> samples;
    };

    using noise_allowance_t = evaluation_noise_allowance_t<scalar_t>;
    gap_audit_t<scalar_t, noise_allowance_t> sut{noise_allowance_t{}};
    scalar_t const last = std::nextafter(scalar_t{8}, scalar_t{0});
    segment_t parent{.left = 0,
        .right = 8,
        .coarse_integral = 8 + 32 * delta,
        .tolerance = delta / 4,
        .depth = 0,
        .samples = {{1, 1 + delta}, {4, 1 + 4 * delta}}};
    refinement_t refinement{
        .left = {.left = 0,
            .right = 4,
            .coarse_integral = 4 + 8 * delta,
            .tolerance = delta / 8,
            .depth = 1,
            .samples = {{3, 1 + 3 * delta}}},
        .right = {.left = 4,
            .right = 8,
            .coarse_integral = 4 + 24 * delta,
            .tolerance = delta / 8,
            .depth = 1,
            .samples = {{6, 1 + 6 * delta}}},
        .refined_integral = 8 + 32 * delta,
        .refined_error = 0,
        .children_resolved = true,
    };
    audited_model_t audited{{}, {{0, 1}, {1, 1 + delta}, {4, 1 + 4 * delta}, {last, 1 + delta* last}}};
};

TEST_F(float128_gap_audit_test_t, accepts_linear_variation_below_float64_precision)
{
    EXPECT_TRUE(sut(integral, parent, refinement, audited, delta / 4, origin_allowance_t<scalar_t>{}).has_value());
}

TEST_F(float128_gap_audit_test_t, detects_hidden_monotone_feature_below_float64_precision)
{
    integral.feature = true;
    EXPECT_EQ(sut(integral, parent, refinement, audited, delta / 4, origin_allowance_t<scalar_t>{}),
        std::unexpected{gap_audit_error_t::residual_exceeds_tolerance});
}

} // namespace
} // namespace crv::quadrature::construction
