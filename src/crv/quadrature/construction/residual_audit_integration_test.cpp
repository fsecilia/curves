// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/quadrature/antiderivative.hpp>
#include <crv/quadrature/construction/adaptive_integrator.hpp>
#include <crv/quadrature/construction/antiderivative_cache_builder.hpp>
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/quadrature/construction/bisector.hpp>
#include <crv/quadrature/construction/residual_audit.hpp>
#include <crv/quadrature/construction/stack_seeder.hpp>
#include <crv/quadrature/construction/subdivider.hpp>
#include <crv/quadrature/integral.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <optional>

namespace crv::quadrature::construction {
namespace {

struct residual_audit_integration_test_t : Test
{
    using scalar_t = float_t;
    using accumulator_t = compensated_accumulator_t<scalar_t>;
    using builder_factory_t = antiderivative_cache_builder_factory_t<scalar_t, accumulator_t>;
    using predicate_t = refinement_predicate_t<scalar_t>;
    using interpolant_factory_t = barycentric_interpolant_factory_t<scalar_t>;
    using parent_audit_t = construction::parent_audit_t<scalar_t, interpolant_factory_t>;
    using gap_audit_t = construction::gap_audit_t<scalar_t>;
    using audit_t = residual_audit_t<scalar_t, parent_audit_t, gap_audit_t>;
    using subdivider_t = construction::subdivider_t<scalar_t, predicate_t, bisector_t, audit_t>;
    using seeder_t = stack_seeder_t<scalar_t>;
    using integrator_t = adaptive_integrator_t<scalar_t, builder_factory_t, subdivider_t, seeder_t>;

    integrator_t integrate{builder_factory_t{},
        subdivider_t{.should_refine = predicate_t{},
            .bisect = bisector_t{},
            .audit_residual = audit_t{parent_audit_t{interpolant_factory_t{}}, gap_audit_t{}}},
        seeder_t{}};

    // Monotone C1 witness from the quadrature investigation: each child is exactly quadratic, while the parent's
    // odd departure from a linear function cancels in the full area but not in fresh partial mean queries.
    struct integrand_t
    {
        scalar_t amplitude;

        auto operator()(scalar_t x) const noexcept -> scalar_t
        {
            auto const z = x / 128.0 - 1.0;
            return 1.0 + x / 512.0 + amplitude * (1.0 + z * abs(z));
        }

        auto mean(scalar_t x) const noexcept -> scalar_t
        {
            auto const z = x / 128.0 - 1.0;
            auto const mean = z <= 0.0 ? -(1.0 - z + z * z) / 3.0 : (z - 1.0) * (z * z + z + 1.0) / (3.0 * (z + 1.0));
            return 1.0 + x / 1024.0 + amplitude * (1.0 + mean);
        }
    };

    using integral_t = quadrature::integral_t<integrand_t, rules::gauss_kronrod_t<scalar_t>>;
    using antiderivative_t = quadrature::antiderivative_t<integral_t>;

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto mean_tolerance = scalar_t{1e-10};
    static constexpr auto integral_tolerance = domain_end * mean_tolerance;
    static constexpr auto query = scalar_t{192};
    static constexpr auto seeds = std::array<scalar_t, 0>{};

    auto build(integrand_t integrand, int_t depth, std::optional<scalar_t> audit_mean_tolerance)
    {
        auto integral = integral_t{integrand, rules::gauss_kronrod_t<scalar_t>{}};
        auto result = integrate(
            sampled_integral_t{integral}, domain_end, integral_tolerance, depth, seeds, audit_mean_tolerance);
        return std::pair{antiderivative_t{std::move(integral), std::move(result.cache)}, result.receipt};
    }
};

TEST_F(residual_audit_integration_test_t, ordinary_comparison_misses_the_symmetric_departure)
{
    auto const integrand = integrand_t{0.25};
    auto const [antiderivative, receipt] = build(integrand, 64, std::nullopt);

    EXPECT_EQ(receipt.segment_count, 1);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_GT(abs(antiderivative.mean_integrand(query) - integrand.mean(query)), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, audited_comparison_detects_the_departure)
{
    auto const integrand = integrand_t{0.25};
    auto const [antiderivative, receipt] = build(integrand, 64, mean_tolerance);

    EXPECT_EQ(receipt.segment_count, 2);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_NEAR(antiderivative.mean_integrand(query), integrand.mean(query), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, detects_low_amplitude_departure)
{
    auto const integrand = integrand_t{1e-4};
    auto const [antiderivative, receipt] = build(integrand, 64, mean_tolerance);

    EXPECT_EQ(receipt.segment_count, 2);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_NEAR(antiderivative.mean_integrand(query), integrand.mean(query), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, reports_depth_limited_audit_without_inflating_error)
{
    auto const integrand = integrand_t{0.25};
    auto const [ordinary, ordinary_receipt] = build(integrand, 0, std::nullopt);
    auto const [audited, audited_receipt] = build(integrand, 0, mean_tolerance);

    EXPECT_EQ(audited_receipt.segment_count, ordinary_receipt.segment_count);
    EXPECT_EQ(audited_receipt.achieved_error, ordinary_receipt.achieved_error);
    EXPECT_EQ(audited_receipt.max_error, ordinary_receipt.max_error);
    EXPECT_EQ(audited(domain_end), ordinary(domain_end));
    EXPECT_TRUE(audited_receipt.refinement_limited);
}

} // namespace
} // namespace crv::quadrature::construction
