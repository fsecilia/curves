// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "evaluation_noise_allowance.hpp"
#include <crv/lib.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <crv/quadrature/construction/subdivider.hpp>
#include <crv/test/test.hpp>
#include <limits>
#include <utility>

namespace crv::quadrature::construction {
namespace {

using scalar_t = float_t;
using sample_t = construction::sample_t<scalar_t>;
using samples_t = construction::samples_t<scalar_t>;
using segment_t = construction::sampled_segment_t<scalar_t>;
using refinement_t = construction::sampled_refinement_t<scalar_t>;
using limits_t = std::numeric_limits<scalar_t>;
using sut_t = evaluation_noise_allowance_t<scalar_t>;

constexpr auto sut = sut_t{};
constexpr auto margin = sut_t::relative_margin;

// both convergence tests allow the same multiple of rounding error
static_assert(margin == refinement_predicate_t<scalar_t>::relative_noise_margin);

// --------------------------------------------------------------------------------------------------------------------
// defect
// --------------------------------------------------------------------------------------------------------------------

// a constant integrand leaves only the noise of its value, wherever it is sampled
static_assert(sut.defect({2.0, 5.0}, {4.0, 5.0}) == margin * 5.0);
static_assert(sut.defect({1024.0, 5.0}, {1026.0, 5.0}) == margin * 5.0);

// the value is the larger magnitude, from either side and with either sign
static_assert(sut.defect({2.0, 1.0}, {4.0, 5.0}) == margin * (5.0 + 4.0 * 4.0 / 2.0));
static_assert(sut.defect({2.0, 5.0}, {4.0, 1.0}) == margin * (5.0 + 4.0 * 4.0 / 2.0));
static_assert(sut.defect({2.0, -5.0}, {4.0, -1.0}) == margin * (5.0 + 4.0 * 4.0 / 2.0));

// the same rise over a narrower gap, or farther from the origin, is noisier
static_assert(sut.defect({3.0, 1.0}, {4.0, 5.0}) == margin * (5.0 + 4.0 * 4.0));
static_assert(sut.defect({14.0, 1.0}, {16.0, 5.0}) == margin * (5.0 + 16.0 * 4.0 / 2.0));

// from the origin, the slope term is the rise
static_assert(sut.defect({0.0, 1.0}, {4.0, 5.0}) == margin * (5.0 + 4.0));

static_assert(sut.defect({0.0, 0.0}, {4.0, 0.0}) == 0.0);

// --------------------------------------------------------------------------------------------------------------------
// area
// --------------------------------------------------------------------------------------------------------------------

constexpr auto area_allowance(
    scalar_t left, scalar_t right, scalar_t area, samples_t left_samples, samples_t right_samples) -> scalar_t
{
    auto const middle = (left + right) / 2;
    auto const parent = segment_t{.left = left, .right = right, .coarse_integral = 0, .tolerance = 0, .depth = 0};
    auto const refinement = refinement_t{
        .left = {.left = left,
            .right = middle,
            .coarse_integral = 0,
            .tolerance = 0,
            .depth = 1,
            .samples = std::move(left_samples)},
        .right = {.left = middle,
            .right = right,
            .coarse_integral = 0,
            .tolerance = 0,
            .depth = 1,
            .samples = std::move(right_samples)},
        .refined_integral = area,
        .refined_error = 0,
        .children_resolved = true,
    };
    return sut.area(parent, refinement);
}

// a constant integrand leaves the noise relative to the area
static_assert(area_allowance(2, 4, 10, {{2.5, 5}}, {{3.5, 5}}) == margin * 10);

// the variation spans both children, in either order and direction
static_assert(area_allowance(2, 4, 10, {{2.75, 3}, {2.25, 1}}, {{3.5, 8}}) == margin * (10 + 4 * 7));
static_assert(area_allowance(2, 4, 10, {{2.25, 8}}, {{3.75, 1}, {3.25, 3}}) == margin * (10 + 4 * 7));
static_assert(area_allowance(2, 4, 10, {{2.25, 1}, {2.75, 8}}, {{3.5, 3}}) == margin * (10 + 4 * 7));

// it is scaled by the interval's right bound, not its width
static_assert(area_allowance(14, 16, 10, {{14.5, 1}}, {{15.5, 8}}) == margin * (10 + 16 * 7));

static_assert(area_allowance(2, 4, -10, {{2.5, -1}}, {{3.5, -8}}) == margin * (10 + 4 * 7));

// without observations there is no slope to estimate
static_assert(area_allowance(2, 4, 10, {}, {}) == margin * 10);

// --------------------------------------------------------------------------------------------------------------------
// overflow
//
// An unrepresentable slope term is omitted, since an infinite allowance would accept any disagreement. Overflow is not
// a constant expression, so these run.
// --------------------------------------------------------------------------------------------------------------------

TEST(quadrature_evaluation_noise_allowance_test, defect_omits_unrepresentable_slope)
{
    EXPECT_EQ(sut.defect({2.0, -limits_t::max()}, {4.0, limits_t::max()}), margin * limits_t::max());
}

TEST(quadrature_evaluation_noise_allowance_test, area_omits_unrepresentable_slope)
{
    EXPECT_EQ(area_allowance(2, 4, 10, {{2.5, -limits_t::max()}}, {{3.5, limits_t::max()}}), margin * 10);
}

} // namespace
} // namespace crv::quadrature::construction
