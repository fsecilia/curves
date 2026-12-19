// SPDX-License-Identifier: MIT

/// \file
/// \brief quadrature contracts on intervals with few representable coordinates
///
/// On such an interval, some of the rule's samples coincide or land on a bound; the rule calls that geometry
/// unresolved. Direct rule operations keep sampling exactly as before, and their results there are documented rather
/// than repaired. Adaptive construction never uses an estimate from unresolved samples as a baseline. A seed or parent
/// with unresolved samples fails without publishing an antiderivative or a receipt. A resolved parent's unresolved
/// children are accepted with the established two-level error, as a structural limit when it misses tolerance.
///
/// Cached antiderivative queries are unchanged: a residual between cache boundaries is never assessed, whatever its
/// geometry, and a narrow residual's effect on the result is attenuated by its width.
///
/// The step integrand rises from 1 to a higher value at k and takes the higher value at k itself. The interval [a, k],
/// with a just below k, therefore lies wholly on the low side apart from its right bound. Some nodes round onto that
/// bound and sample the high side. The mirrored interval [k, b] has no such sample and is integrated exactly.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace crv::quadrature {
namespace {

struct quadrature_narrow_interval_integration_test_t : Test
{
    using scalar_t = float_t;
    using rule_t = rules::gauss_kronrod_t<scalar_t>;
    using factory_t = antiderivative_factory_t<scalar_t>;
    using receipt_t = factory_t::receipt_t;

    struct step_t
    {
        scalar_t location;
        scalar_t jump = scalar_t{1};

        auto operator()(scalar_t x) const -> scalar_t { return x < location ? scalar_t{1} : scalar_t{1} + jump; }
    };

    // matches the tolerance per unit width used for authored sensitivity curves
    static constexpr auto relative_tolerance = scalar_t{1e-10};

    static auto below(scalar_t x) -> scalar_t { return std::nextafter(x, scalar_t{0}); }
    static auto above(scalar_t x) -> scalar_t { return std::nextafter(x, 2 * x); }

    // seeds the narrow interval as its own partition, which the seeder accepts as valid
    static auto construct(step_t const& step, scalar_t left, scalar_t right, scalar_t domain_end) -> receipt_t
    {
        return factory_t{}(step, domain_end, domain_end * relative_tolerance, std::array{left, right}).receipt;
    }

    static auto cannot_assess(scalar_t left, scalar_t right)
    {
        using error_t = adaptive_error_t<scalar_t>;
        return throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::no_interior_midpoint, .left = left, .right = right});
    }

    rule_t rule;
};

// --------------------------------------------------------------------------------------------------------------------
// rule results
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_narrow_rule_integration_test_t : quadrature_narrow_interval_integration_test_t,
                                                   WithParamInterface<float_t>
{
    scalar_t const k = GetParam();
    scalar_t const left = below(k);
    scalar_t const width = k - left;
    step_t const step{.location = k};
};

// the classification identifies the geometry behind each of the results below
TEST_P(quadrature_narrow_rule_integration_test_t, geometry_below_step_is_unresolved)
{
    EXPECT_FALSE(rule.resolves(left, k));
}

// The area is 55% high, but the embedded error covers only a tenth of that. An embedded error from unresolved geometry
// is not evidence of accuracy, which is why construction never relies on one.
TEST_P(quadrature_narrow_rule_integration_test_t, estimate_understates_error_below_step)
{
    auto const estimate = rule.estimate(left, k, step);
    EXPECT_GT(abs(estimate.sum - width), 10 * estimate.error);
}

// direct integration keeps its arithmetic on unresolved geometry; it has no error channel
TEST_P(quadrature_narrow_rule_integration_test_t, integral_samples_wrong_side_below_step)
{
    EXPECT_NEAR(rule.integrate(left, k, step) / width, 1.552, 1e-3);
}

// the direct mean has no error channel either, and no small width to hide the discrepancy
TEST_P(quadrature_narrow_rule_integration_test_t, mean_samples_wrong_side_below_step)
{
    EXPECT_NEAR(rule.average(left, k, step), 1.552, 1e-3);
}

// unresolved geometry is not necessarily wrong: this interval has no sample on the far side of the step
TEST_P(quadrature_narrow_rule_integration_test_t, unresolved_geometry_above_step_is_still_exact)
{
    ASSERT_FALSE(rule.resolves(k, above(k)));
    EXPECT_EQ(rule.integrate(k, above(k), step), (above(k) - k) * (scalar_t{1} + step.jump));
}

INSTANTIATE_TEST_SUITE_P(steps, quadrature_narrow_rule_integration_test_t, Values(2.0, 3.0, 64.0));

// --------------------------------------------------------------------------------------------------------------------
// adaptive construction
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_narrow_construction_integration_test_t : quadrature_narrow_interval_integration_test_t,
                                                           WithParamInterface<float_t>
{
    static constexpr auto domain_end = scalar_t{256};

    scalar_t const k = GetParam();
};

// the rule integrates this side exactly, but construction still cannot assess that
TEST_P(quadrature_narrow_construction_integration_test_t, partition_above_step_cannot_be_assessed)
{
    EXPECT_THAT([&] { construct({.location = k}, k, above(k), domain_end); }, cannot_assess(k, above(k)));
}

// this was once reported as exhausted refinement, although nothing could be refined
TEST_P(quadrature_narrow_construction_integration_test_t, partition_below_step_cannot_be_assessed)
{
    EXPECT_THAT([&] { construct({.location = k}, below(k), k, domain_end); }, cannot_assess(below(k), k));
}

// This once claimed convergence while the true error exceeded the interval's share of the tolerance. One child repeated
// its parent, so the subdivision difference was zero and only the understated rule error remained. The rule still
// understates it; construction no longer relies on that here.
TEST_P(quadrature_narrow_construction_integration_test_t, small_step_no_longer_converges_falsely)
{
    auto const step = step_t{.location = k, .jump = 1e-9};
    auto const left = below(k);
    auto const width = k - left;
    ASSERT_GT(rule.integrate(left, k, step) - width, 5 * relative_tolerance * width);

    EXPECT_THAT([&] { construct(step, left, k, domain_end); }, cannot_assess(left, k));
}

// One more representable scalar makes the midpoint strict. This once claimed convergence too, because the parent's
// coarse area sampled the wrong side of the step just as its children did. The parent's samples are unresolved, so its
// area cannot serve as a baseline.
TEST_P(quadrature_narrow_construction_integration_test_t, small_step_with_strict_midpoint_cannot_be_assessed)
{
    auto const step = step_t{.location = k, .jump = 1e-9};
    auto const left = below(below(k));
    auto const middle = below(k);
    auto const width = k - left;
    auto const area = rule.integrate(left, middle, step) + rule.integrate(middle, k, step);
    ASSERT_GT(area - width, 2 * relative_tolerance * width);

    EXPECT_THAT([&] { construct(step, left, k, domain_end); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(adaptive_error_t<scalar_t>{
            .reason = adaptive_error_reason_t::unresolved_parent_geometry, .left = left, .right = k}));
}

// a seed many steps wide is still rejected when its samples are unresolved
TEST_P(quadrature_narrow_construction_integration_test_t, wider_unresolved_seed_cannot_be_assessed)
{
    auto left = k;
    for (auto step = 0; step < 117; ++step) left = below(left);
    ASSERT_FALSE(rule.resolves(left, k));

    EXPECT_THAT([&] { construct({.location = k, .jump = 1e-9}, left, k, domain_end); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(adaptive_error_t<scalar_t>{
            .reason = adaptive_error_reason_t::unresolved_parent_geometry, .left = left, .right = k}));
}

INSTANTIATE_TEST_SUITE_P(steps, quadrature_narrow_construction_integration_test_t, Values(2.0, 3.0, 64.0));

// --------------------------------------------------------------------------------------------------------------------
// resolved parent, unresolved children
//
// The seed [left, right] is resolved, but its halves are not. Construction accepts the children's summed area. Its
// error is the larger of their embedded errors and their discrepancy from the parent's coarse area, which comes from
// resolved samples. Neither child is refined further.
//
// The domain ends at right and the integrand is zero below left, so the cached total is exactly the seed's accepted
// area, and the receipt's error is exactly its claimed error. Accuracy is judged against analytic integrals, never
// against the rule's own estimates. These cases are observations, not a guarantee that the claimed error always covers
// the actual error.
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_degraded_children_integration_test_t : quadrature_narrow_interval_integration_test_t
{
    static constexpr auto right = scalar_t{64};

    struct result_t
    {
        scalar_t accepted_area;
        receipt_t receipt;
    };

    static auto steps_below(scalar_t x, int_t count) -> scalar_t
    {
        for (; count > 0; --count) x = below(x);
        return x;
    }

    static auto share(scalar_t left) -> scalar_t { return relative_tolerance * (right - left); }

    // the seed's tolerance share is relative_tolerance times its width
    template <typename integrand_t> static auto build(integrand_t integrand, scalar_t left) -> result_t
    {
        auto const result = factory_t{}(integrand, right, right * relative_tolerance, std::array{left});
        return {.accepted_area = result.antiderivative(right), .receipt = result.receipt};
    }

    // verifies the geometry each case depends on, rather than assuming a step count
    auto has_degraded_children(scalar_t left) const -> bool
    {
        auto const middle = std::midpoint(left, right);
        return rule.resolves(left, right) && !(rule.resolves(left, middle) && rule.resolves(middle, right));
    }
};

// A step at the right bound has no area on the seed. The parent's resolved samples miss it, so the parent is exact
// here, but the unresolved children sample the step. Their discrepancy from the parent is exactly the area they
// publish, so the claimed error covers it.
struct quadrature_degraded_endpoint_step_integration_test_t : quadrature_degraded_children_integration_test_t
{
    scalar_t const left = steps_below(right, 150);

    static auto step(scalar_t jump)
    {
        return [=](scalar_t x) { return x < right ? scalar_t{0} : jump; };
    }

    auto build_step(scalar_t jump) const -> result_t { return build(step(jump), left); }
};

TEST_F(quadrature_degraded_endpoint_step_integration_test_t, small_step_converges)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_FALSE(build_step(1e-9).receipt.refinement_limited);
}

TEST_F(quadrature_degraded_endpoint_step_integration_test_t, small_step_claims_exactly_the_published_error)
{
    ASSERT_TRUE(has_degraded_children(left));
    auto const result = build_step(1e-9);
    EXPECT_THAT(abs(result.accepted_area), AllOf(Gt(0.0), Eq(result.receipt.achieved_error)));
}

TEST_F(quadrature_degraded_endpoint_step_integration_test_t, small_step_error_is_within_share)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_LT(build_step(1e-9).receipt.achieved_error, share(left));
}

TEST_F(quadrature_degraded_endpoint_step_integration_test_t, large_step_is_refinement_limited)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_TRUE(build_step(1).receipt.refinement_limited);
}

TEST_F(quadrature_degraded_endpoint_step_integration_test_t, large_step_claims_exactly_the_published_error)
{
    ASSERT_TRUE(has_degraded_children(left));
    auto const result = build_step(1);
    EXPECT_THAT(abs(result.accepted_area), AllOf(Gt(0.0), Eq(result.receipt.achieved_error)));
}

// the limited seed is accepted as one segment beside the empty prefix; neither child was refined
TEST_F(quadrature_degraded_endpoint_step_integration_test_t, large_step_children_are_not_refined)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_EQ(build_step(1).receipt.segment_count, 2);
}

// A steep but continuous transition, from the design follow-up, with a real approximation error at the parent. The
// parent's embedded error understates that error, so accepting the parent with it would claim false convergence. The
// children's area is more accurate, and its claimed error covers its actual error.
struct quadrature_degraded_steep_tanh_integration_test_t : quadrature_degraded_children_integration_test_t
{
    static constexpr auto amplitude = scalar_t{1e-7};

    scalar_t const left = steps_below(right, 200);
    scalar_t const width = right - left;
    scalar_t const center = left + scalar_t{0.37} * width;
    scalar_t const scale = width / scalar_t{5};

    // log(cosh(z)), without overflow
    static auto log_cosh(scalar_t z) -> scalar_t
    {
        z = abs(z);
        return z + std::log1p(std::exp(scalar_t{-2} * z)) - std::numbers::ln2_v<scalar_t>;
    }

    auto integrand() const
    {
        return [left = left, center = center, scale = scale](
                   scalar_t x) { return x < left ? scalar_t{0} : amplitude * std::tanh((x - center) / scale); };
    }

    auto exact_area() const -> scalar_t
    {
        return amplitude * scale * (log_cosh((right - center) / scale) - log_cosh((left - center) / scale));
    }
};

TEST_F(quadrature_degraded_steep_tanh_integration_test_t, converges)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_FALSE(build(integrand(), left).receipt.refinement_limited);
}

TEST_F(quadrature_degraded_steep_tanh_integration_test_t, claimed_error_covers_actual_error)
{
    ASSERT_TRUE(has_degraded_children(left));
    auto const result = build(integrand(), left);
    EXPECT_LE(abs(result.accepted_area - exact_area()), result.receipt.achieved_error);
}

TEST_F(quadrature_degraded_steep_tanh_integration_test_t, actual_error_is_within_share)
{
    ASSERT_TRUE(has_degraded_children(left));
    EXPECT_LT(abs(build(integrand(), left).accepted_area - exact_area()), share(left));
}

// --------------------------------------------------------------------------------------------------------------------
// seed assessment before sampling
//
// 1/sqrt(x - left) is integrable on the seed but has no value at left, so the integrand throws there. A seed that
// cannot be assessed is rejected before anything is sampled. A resolved seed is integrated, but its unresolved halves
// sample left and the failure propagates. Retaining the parent would avoid that sample, at the costs that kept it from
// being chosen.
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_seed_assessment_integration_test_t : quadrature_degraded_children_integration_test_t
{
    struct domain_error_t : std::domain_error
    {
        using std::domain_error::domain_error;
    };

    static auto singular_at(scalar_t left)
    {
        return [=](scalar_t x) {
            if (x == left) throw domain_error_t{"sampled the singular bound"};
            return x < left ? scalar_t{0} : scalar_t{1} / std::sqrt(x - left);
        };
    }
};

TEST_F(quadrature_seed_assessment_integration_test_t, unresolved_seed_is_rejected_before_sampling_singular_bound)
{
    auto const left = steps_below(right, 117);
    ASSERT_FALSE(rule.resolves(left, right));

    EXPECT_THAT([&] { build(singular_at(left), left); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(adaptive_error_t<scalar_t>{
            .reason = adaptive_error_reason_t::unresolved_parent_geometry, .left = left, .right = right}));
}

TEST_F(quadrature_seed_assessment_integration_test_t, unresolved_children_still_sample_singular_bound)
{
    auto const left = steps_below(right, 150);
    ASSERT_TRUE(has_degraded_children(left));

    EXPECT_THROW(build(singular_at(left), left), domain_error_t);
}

// --------------------------------------------------------------------------------------------------------------------
// residual queries
//
// A query just above a cache boundary a uses a residual over [a, x] whose samples are unresolved. Queries do not reject
// that. Instead, the residual's effect is bounded by its width: an error delta in the residual mean changes F(x) by
// (x - a) delta, and changes the conditioned mean by (1 - r) delta, where r is the represented ratio a/x. Rounding of
// that ratio and of the final arithmetic adds to these separately, so each bound carries an explicit allowance for it.
// --------------------------------------------------------------------------------------------------------------------

struct residual_query_case_t
{
    char const* name;
    int_t steps_above_boundary;
};

struct quadrature_residual_query_integration_test_t : quadrature_narrow_interval_integration_test_t,
                                                      WithParamInterface<residual_query_case_t>
{
    static constexpr auto boundary = scalar_t{3};
    static constexpr auto domain_end = scalar_t{8};
    static constexpr auto epsilon = std::numeric_limits<scalar_t>::epsilon();

    scalar_t const x = [] {
        auto result = boundary;
        for (auto step = int_t{0}; step < GetParam().steps_above_boundary; ++step) result = above(result);
        return result;
    }();

    // the represented ratio a/x and its rounding error; the fused residual of the division is exact
    scalar_t const ratio = boundary / x;
    scalar_t const ratio_rounding = abs(std::fma(ratio, x, -boundary)) / x;

    // boundary is a partition point, so it is a cache boundary
    template <typename integrand_t> static auto build(integrand_t integrand)
    {
        return factory_t{}(integrand, domain_end, domain_end * relative_tolerance, std::array{boundary}).antiderivative;
    }
};

// smooth integrands of either sign: the queries succeed and match the analytic result
TEST_P(quadrature_residual_query_integration_test_t, smooth_integral_matches_exact)
{
    ASSERT_FALSE(rule.resolves(boundary, x));
    auto const antiderivative = build([](scalar_t t) { return -t * t; });
    EXPECT_NEAR(antiderivative(x), -x * x * x / 3, 4 * epsilon * x * x * x / 3);
}

TEST_P(quadrature_residual_query_integration_test_t, smooth_mean_matches_exact)
{
    ASSERT_FALSE(rule.resolves(boundary, x));
    auto const antiderivative = build([](scalar_t t) { return t * t; });
    EXPECT_NEAR(antiderivative.mean_integrand(x), x * x / 3, 4 * epsilon * x * x / 3);
}

// The step is 1 up to and including the boundary and 2 above it, so the residual's samples at the boundary take the
// wrong side. The raw residual mean misses 2 by more than half at one step and by about 1% when only the outermost
// nodes touch the boundary, but the query attenuates that error.
struct quadrature_residual_step_query_integration_test_t : quadrature_residual_query_integration_test_t
{
    static auto step(scalar_t t) -> scalar_t { return t <= boundary ? scalar_t{1} : scalar_t{2}; }

    scalar_t const residual_mean = rule.average(boundary, x, &step);
    scalar_t const residual_mean_error = abs(residual_mean - scalar_t{2});
};

TEST_P(quadrature_residual_step_query_integration_test_t, raw_residual_mean_samples_wrong_side)
{
    ASSERT_FALSE(rule.resolves(boundary, x));
    EXPECT_GT(residual_mean_error, 1e-3);
}

TEST_P(quadrature_residual_step_query_integration_test_t, integral_error_is_bounded_by_residual_width)
{
    auto const exact = boundary + scalar_t{2} * (x - boundary);
    auto const actual = build(&step)(x);
    EXPECT_LE(abs(actual - exact), (x - boundary) * residual_mean_error + 2 * epsilon * exact);
}

TEST_P(quadrature_residual_step_query_integration_test_t, mean_error_is_attenuated_by_prefix_ratio)
{
    auto const exact = scalar_t{1} + (x - boundary) / x;
    auto const actual = build(&step).mean_integrand(x);
    auto const attenuation = (scalar_t{1} - ratio + ratio_rounding) * residual_mean_error;
    EXPECT_LE(abs(actual - exact), attenuation + 2 * epsilon * exact);
}

residual_query_case_t const residual_query_cases[] = {
    {"one_step", 1},
    {"seven_steps", 7},
    {"widest_unresolved", 117},
};
INSTANTIATE_TEST_SUITE_P(residuals, quadrature_residual_query_integration_test_t, ValuesIn(residual_query_cases),
    test_name_generator_t<residual_query_case_t>{});
INSTANTIATE_TEST_SUITE_P(residuals, quadrature_residual_step_query_integration_test_t, ValuesIn(residual_query_cases),
    test_name_generator_t<residual_query_case_t>{});

// Spacing just below 2048 equals the minimum refinement width. The same spacing one binade higher exceeds it, so
// nothing but the midpoint itself stops refinement there. Construction once repeated the interval to the depth limit
// and cached 67 segments, most with no width. This is outside the production domain of 256.
TEST_F(quadrature_narrow_interval_integration_test_t, interval_wider_than_minimum_cannot_be_assessed)
{
    constexpr auto k = scalar_t{4096};
    EXPECT_THAT([&] { construct({.location = k}, below(k), k, scalar_t{8192}); }, cannot_assess(below(k), k));
}

} // namespace
} // namespace crv::quadrature
