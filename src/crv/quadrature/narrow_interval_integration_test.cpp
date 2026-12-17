// SPDX-License-Identifier: MIT

/// \file
/// \brief records unresolved quadrature behavior on intervals with few representable coordinates
///
/// These tests describe what the code does today, not what it should do. Every expectation marked "unresolved" is a
/// known defect, kept here so the adaptive assessment contract can be designed against a concrete case. Change such an
/// expectation when that contract changes; do not preserve the behavior for its own sake.
///
/// The integrand steps from 1 to a higher value at k and takes the higher value at k itself. The interval [a, k], with
/// a just below k, therefore lies wholly on the low side apart from its right bound. Some nodes round onto that bound
/// and sample the high side. The mirrored interval [k, b] has no such sample and is integrated exactly.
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

// unresolved: the area is 55% high, but the reported error covers only a tenth of that
TEST_P(quadrature_narrow_rule_integration_test_t, estimate_understates_error_below_step)
{
    auto const estimate = rule.estimate(left, k, step);
    EXPECT_GT(abs(estimate.sum - width), 10 * estimate.error);
}

// unresolved: a residual integral has no error channel at all
TEST_P(quadrature_narrow_rule_integration_test_t, residual_integral_samples_wrong_side_below_step)
{
    EXPECT_NEAR(rule.integrate(left, k, step) / width, 1.552, 1e-3);
}

// unresolved: a residual mean has no error channel either, and no small width to hide the discrepancy
TEST_P(quadrature_narrow_rule_integration_test_t, residual_mean_samples_wrong_side_below_step)
{
    EXPECT_NEAR(rule.average(left, k, step), 1.552, 1e-3);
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

// unresolved: one more representable scalar makes the midpoint strict, and the same false convergence returns
//
// A strict midpoint keeps subdivision safe. It does not make the assessment of a narrow interval reliable.
TEST_P(quadrature_narrow_construction_integration_test_t, small_step_still_converges_falsely_when_splittable)
{
    auto const step = step_t{.location = k, .jump = 1e-9};
    auto const left = below(below(k));
    auto const middle = below(k);
    auto const width = k - left;
    auto const area = rule.integrate(left, middle, step) + rule.integrate(middle, k, step);
    ASSERT_GT(area - width, 2 * relative_tolerance * width);

    EXPECT_FALSE(construct(step, left, k, domain_end).refinement_limited);
}

INSTANTIATE_TEST_SUITE_P(steps, quadrature_narrow_construction_integration_test_t, Values(2.0, 3.0, 64.0));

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
