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
#include <crv/test/test.hpp>
#include <array>
#include <cmath>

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

TEST_P(quadrature_narrow_construction_integration_test_t, partition_above_step_converges)
{
    auto const receipt = construct({.location = k}, k, above(k), domain_end);
    EXPECT_FALSE(receipt.refinement_limited);
}

// unresolved: a valid partition is reported as exhausted refinement, although nothing could be refined
TEST_P(quadrature_narrow_construction_integration_test_t, partition_below_step_is_refinement_limited)
{
    auto const receipt = construct({.location = k}, below(k), k, domain_end);
    EXPECT_TRUE(receipt.refinement_limited);
}

// unresolved: construction claims convergence while the true error exceeds the interval's share of the tolerance
//
// The midpoint equals a bound, so one child repeats its parent and the subdivision difference is zero. Only the
// understated rule error remains, and here it falls below the tolerance.
TEST_P(quadrature_narrow_construction_integration_test_t, small_step_converges_falsely)
{
    auto const step = step_t{.location = k, .jump = 1e-9};
    auto const left = below(k);
    auto const width = k - left;
    ASSERT_GT(rule.integrate(left, k, step) - width, 5 * relative_tolerance * width);

    auto const receipt = construct(step, left, k, domain_end);
    EXPECT_FALSE(receipt.refinement_limited);
}

INSTANTIATE_TEST_SUITE_P(steps, quadrature_narrow_construction_integration_test_t, Values(2.0, 3.0, 64.0));

// Spacing just below 2048 equals the minimum refinement width, so an interval that cannot be split there is still
// limited. The same spacing one binade higher exceeds that width. This is outside the production domain of 256.
struct quadrature_unsplittable_interval_integration_test_t : quadrature_narrow_interval_integration_test_t
{
    static constexpr auto k = scalar_t{4096};
    static constexpr auto domain_end = scalar_t{8192};

    auto construct_below_step() const -> receipt_t { return construct({.location = k}, below(k), k, domain_end); }
};

#if defined NDEBUG

// unresolved: bisection repeats to the depth limit and caches many zero-width segments
TEST_F(quadrature_unsplittable_interval_integration_test_t, caches_duplicate_boundaries)
{
    auto const receipt = construct_below_step();
    EXPECT_TRUE(receipt.refinement_limited);
    EXPECT_EQ(receipt.segment_count, 67);
}

#elif defined CRV_ENABLE_DEATH_TESTS

// unresolved: the cache builder asserts on the first zero-width segment
TEST_F(quadrature_unsplittable_interval_integration_test_t, duplicate_boundary_aborts)
{
    EXPECT_DEATH(static_cast<void>(construct_below_step()), "boundaries must be monotonically increasing");
}

#endif

} // namespace
} // namespace crv::quadrature
