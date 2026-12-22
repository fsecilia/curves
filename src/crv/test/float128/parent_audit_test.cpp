// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/quadrature/construction/evaluation_noise_allowance.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/parent_audit.hpp>
#include <crv/test/test.hpp>

namespace crv::quadrature::construction {
namespace {

struct float128_parent_audit_test_t : Test
{
    using scalar_t = float128_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using factory_t = barycentric_interpolant_factory_t<scalar_t>;

    using noise_allowance_t = evaluation_noise_allowance_t<scalar_t>;
    parent_audit_t<scalar_t, factory_t, noise_allowance_t> sut{factory_t{}, noise_allowance_t{}};

    static constexpr auto delta = scalar_t{0x1p-80};

    struct integral_t
    {
        auto evaluate_integrand(scalar_t x) const -> scalar_t { return scalar_t{1} + delta * x; }
    };
    integral_t integral;

    segment_t parent{.left = 0,
        .right = 4,
        .coarse_integral = 4 + 8 * delta,
        .tolerance = delta / 4,
        .depth = 0,
        .samples = {{1, 1 + delta}, {2, 1 + 2 * delta}, {3, 1 + 3 * delta}}};
    refinement_t refinement{
        .left = {.left = 0,
            .right = 2,
            .coarse_integral = 2 + 2 * delta,
            .tolerance = delta / 8,
            .depth = 1,
            .samples = {{scalar_t{0.5}, 1 + delta / 2}}},
        .right = {.left = 2,
            .right = 4,
            .coarse_integral = 2 + 6 * delta,
            .tolerance = delta / 8,
            .depth = 1,
            .samples = {{scalar_t{2.5}, 1 + 5 * delta / 2}}},
        .refined_integral = 4 + 8 * delta,
        .refined_error = 0,
        .children_resolved = true,
    };
};

TEST_F(float128_parent_audit_test_t, accepts_linear_model_below_float64_precision)
{
    EXPECT_TRUE(sut(integral, parent, refinement, delta / 4, origin_allowance_t<scalar_t>{}).has_value());
}

TEST_F(float128_parent_audit_test_t, detects_disagreement_below_float64_precision)
{
    refinement.right.samples.front().value += delta;

    auto const result = sut(integral, parent, refinement, delta / 4, origin_allowance_t<scalar_t>{});
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), parent_audit_error_t::residual_exceeds_tolerance);
}

} // namespace
} // namespace crv::quadrature::construction
