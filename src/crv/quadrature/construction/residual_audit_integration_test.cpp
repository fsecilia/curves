// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/math/compensated_accumulator.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/construction/antiderivative_cache_builder.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <gmock/gmock.h>
#include <type_traits>

namespace crv::quadrature::construction {
namespace {

struct residual_audit_integration_test_t : Test
{
    using scalar_t = float_t;
    quadrature::antiderivative_factory_t<scalar_t> factory;
    quadrature::monotone_antiderivative_factory_t<scalar_t> monotone_factory;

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

    static_assert(
        std::same_as<decltype(factory)::result_t<integrand_t>, decltype(monotone_factory)::result_t<integrand_t>>);

    struct constant_integrand_t
    {
        auto operator()(scalar_t) const noexcept -> scalar_t { return 3.0; }
    };

    struct unobservable_rule_t
    {
        using scalar_t = residual_audit_integration_test_t::scalar_t;
        struct estimate_t
        {
            scalar_t sum;
            scalar_t error;
        };

        auto estimate(scalar_t left, scalar_t right, constant_integrand_t const& integrand) const noexcept -> estimate_t
        {
            return {integrate(left, right, integrand), 0.0};
        }
        auto integrate(scalar_t left, scalar_t right, constant_integrand_t const& integrand) const noexcept -> scalar_t
        {
            return (right - left) * integrand(left);
        }
        auto average(scalar_t left, scalar_t, constant_integrand_t const& integrand) const noexcept -> scalar_t
        {
            return integrand(left);
        }
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return left < right; }
    };
    static_assert(!observes_samples<quadrature::integral_t<constant_integrand_t, unobservable_rule_t>, scalar_t>);

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto mean_tolerance = scalar_t{1e-10};
    static constexpr auto integral_tolerance = domain_end * mean_tolerance;
    static constexpr auto query = scalar_t{192};
};

TEST_F(residual_audit_integration_test_t, factory_accepts_rule_without_observation_support)
{
    auto const result = factory(constant_integrand_t{}, domain_end, integral_tolerance, 64, unobservable_rule_t{});
    EXPECT_EQ(result.antiderivative.mean_integrand(query), 3.0);
}

TEST_F(residual_audit_integration_test_t, rule_comparison_misses_the_symmetric_departure)
{
    auto const integrand = integrand_t{0.25};
    auto const [antiderivative, receipt] = factory(integrand, domain_end, integral_tolerance, 64);

    EXPECT_EQ(receipt.segment_count, 1);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_GT(abs(antiderivative.mean_integrand(query) - integrand.mean(query)), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, audited_comparison_detects_the_departure)
{
    auto const integrand = integrand_t{0.25};
    auto const [antiderivative, receipt]
        = monotone_factory(integrand, domain_end, integral_tolerance, mean_tolerance, 64);

    EXPECT_EQ(receipt.segment_count, 2);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_NEAR(antiderivative.mean_integrand(query), integrand.mean(query), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, detects_low_amplitude_departure)
{
    auto const integrand = integrand_t{1e-4};
    auto const [antiderivative, receipt]
        = monotone_factory(integrand, domain_end, integral_tolerance, mean_tolerance, 64);

    EXPECT_EQ(receipt.segment_count, 2);
    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_NEAR(antiderivative.mean_integrand(query), integrand.mean(query), mean_tolerance);
}

TEST_F(residual_audit_integration_test_t, reports_depth_limited_audit_without_inflating_error)
{
    auto const integrand = integrand_t{0.25};
    auto const [antiderivative, receipt] = factory(integrand, domain_end, integral_tolerance, 0);
    auto const [audited, audited_receipt]
        = monotone_factory(integrand, domain_end, integral_tolerance, mean_tolerance, 0);

    EXPECT_EQ(audited_receipt.segment_count, receipt.segment_count);
    EXPECT_EQ(audited_receipt.achieved_error, receipt.achieved_error);
    EXPECT_EQ(audited_receipt.max_error, receipt.max_error);
    EXPECT_EQ(audited(domain_end), antiderivative(domain_end));
    EXPECT_TRUE(audited_receipt.refinement_limited);
}

// covers a steep integrand whose own rounding exceeds the requested tolerance
//
// The logarithm's rounding is magnified by the exponent, so nearby values disagree by far more than 1e-10 no matter how
// finely the interval is divided. Neither the rule comparison nor the audits may treat that as unresolved shape.
struct evaluation_noise_integration_test_t : Test
{
    using scalar_t = float_t;
    quadrature::monotone_antiderivative_factory_t<scalar_t> factory;

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto mean_tolerance = scalar_t{1e-10};
    static constexpr auto amplitude = scalar_t{1e4};
    static constexpr auto exponent = scalar_t{1000};

    // power of x relative to the domain end, by way of a rounded logarithm
    static auto power(scalar_t x) noexcept -> scalar_t
    {
        return std::exp(exponent * (std::log(x) - std::log(domain_end)));
    }

    static auto integrand(scalar_t x) noexcept -> scalar_t { return x == 0 ? 1 : 1 + amplitude * power(x); }
    static auto mean(scalar_t x) noexcept -> scalar_t { return 1 + amplitude * power(x) / (exponent + 1); }
};

TEST_F(evaluation_noise_integration_test_t, resolves_steep_shape_without_subdividing_noise)
{
    auto const [antiderivative, receipt] = factory(integrand, domain_end, domain_end * mean_tolerance, mean_tolerance);

    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_LT(receipt.segment_count, 20);
    EXPECT_NEAR(antiderivative.mean_integrand(domain_end), mean(domain_end), mean_tolerance);
    EXPECT_NEAR(antiderivative.mean_integrand(255.9), mean(255.9), mean_tolerance);
    EXPECT_NEAR(antiderivative.mean_integrand(255.0), mean(255.0), mean_tolerance);
}

// covers an integrand that can never settle, because its noise exceeds any allowance for rounding
struct assessment_budget_integration_test_t : Test
{
    using scalar_t = float_t;
    quadrature::monotone_antiderivative_factory_t<scalar_t> factory;

    // the seed and both children of each assessment sample 15 nodes, and no segment here gets as far as an audit
    static constexpr auto evaluations_per_rule = int_t{15};
    static constexpr auto assessment_limit = int_t{4096};
    static constexpr auto depth_limit = int_t{64};

    // alternates between adjacent representable coordinates
    int_t evaluations = 0;
    auto integrand(scalar_t x) -> scalar_t
    {
        ++evaluations;
        return std::bit_cast<uint64_t>(x) % 2 == 0 ? scalar_t{1} : scalar_t{1.001};
    }
};

TEST_F(assessment_budget_integration_test_t, stops_and_reports_when_refinement_never_settles)
{
    auto const [antiderivative, receipt]
        = factory([this](scalar_t x) { return integrand(x); }, 256.0, 256e-10, 1e-10, depth_limit);

    EXPECT_TRUE(receipt.refinement_limited);

    // at most one segment is left at each depth
    EXPECT_GT(evaluations, evaluations_per_rule * 2 * assessment_limit);
    EXPECT_LE(evaluations, evaluations_per_rule * (1 + 2 * (assessment_limit + depth_limit + 1)));

    // every sample is within this distance of 1, so whatever was accepted is too
    EXPECT_NEAR(antiderivative.mean_integrand(256.0), 1.0005, 0.0005);
}

// Small powers of x approach the origin so slowly that the interval touching 0 cannot meet a tolerance proportional to
// its width.
struct origin_allowance_integration_test_t : Test
{
    using scalar_t = float_t;
    using factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    factory_t factory;

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto mean_tolerance = scalar_t{1e-10};
    static constexpr auto area_tolerance = domain_end * mean_tolerance;
    static constexpr auto first_query = scalar_t{0x1p-52};
    static constexpr auto depth_limit = int_t{64};
    static constexpr auto no_critical_points = std::array<scalar_t, 0>{};

    struct power_t
    {
        scalar_t exponent;

        auto operator()(scalar_t x) const noexcept -> scalar_t { return std::pow(x, exponent); }
        auto mean(scalar_t x) const noexcept -> scalar_t { return std::pow(x, exponent) / (exponent + 1); }
    };

    // jumps at the origin, which is the slowest that the interval touching 0 can converge
    struct onset_t
    {
        scalar_t height;

        auto operator()(scalar_t x) const noexcept -> scalar_t { return x > 0 ? height : 0; }
    };

    // builds with a known first query
    auto build(auto const& integrand) const
    {
        return factory(
            integrand, domain_end, area_tolerance, mean_tolerance, first_query, no_critical_points, depth_limit);
    }
};

struct origin_allowance_power_integration_test_t : origin_allowance_integration_test_t, WithParamInterface<float_t>
{
    power_t const power{GetParam()};
};

TEST_P(origin_allowance_power_integration_test_t, resolves_means_from_first_query)
{
    auto const [antiderivative, receipt] = build(power);

    EXPECT_FALSE(receipt.refinement_limited);
    for (auto const x : {first_query, 0x1p-51, 0x1p-40, 0x1p-26, 1e-3, 1.0, 100.0, domain_end})
    {
        EXPECT_NEAR(antiderivative.mean_integrand(x), power.mean(x), mean_tolerance);
    }
}

// approaches the origin too slowly to settle before the ordinary depth limit
struct origin_allowance_slow_power_integration_test_t : origin_allowance_power_integration_test_t
{};

TEST_P(origin_allowance_slow_power_integration_test_t, remains_limited_without_first_query)
{
    auto const [antiderivative, receipt]
        = factory(power, domain_end, area_tolerance, mean_tolerance, no_critical_points, depth_limit);

    EXPECT_TRUE(receipt.refinement_limited);
}

INSTANTIATE_TEST_SUITE_P(exponents, origin_allowance_power_integration_test_t, Values(0.5, 0.1, 0.01));
INSTANTIATE_TEST_SUITE_P(exponents, origin_allowance_slow_power_integration_test_t, Values(0.1, 0.01));

TEST_F(origin_allowance_integration_test_t, onset_converges_within_origin_depth_limit)
{
    auto const [antiderivative, receipt] = build(onset_t{1e6});

    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_LE(receipt.segment_count, construction::origin_allowance_t<scalar_t>::depth_limit + 1);
    EXPECT_NEAR(antiderivative.mean_integrand(first_query), 1e6, 1e6 * 0x1p-46);
}

// Bisection only reaches a rise this close to 0 after the ordinary depth limit, so it must be allowed to go on from
// there. The rise ends away from any bisection boundary, or it would settle at once.
TEST_F(origin_allowance_integration_test_t, rise_before_first_query_settles)
{
    static constexpr auto rise_end = first_query / 25;
    auto const [antiderivative, receipt] = build([](scalar_t x) { return std::min(x / rise_end, scalar_t{1}); });

    EXPECT_FALSE(receipt.refinement_limited);
    EXPECT_NEAR(antiderivative.mean_integrand(first_query), 1 - scalar_t{1} / 50, mean_tolerance);
}

// The interval that touches 0 stops far below the first query, so no mean ever divides by its own right bound.
TEST_F(origin_allowance_integration_test_t, limited_mean_error_is_no_earlier_than_first_query)
{
    auto const [antiderivative, receipt] = build(onset_t{1e12});

    ASSERT_TRUE(receipt.limited_mean_error);
    EXPECT_EQ(receipt.limited_mean_error->coordinate, first_query);
}

TEST_F(origin_allowance_integration_test_t, onset_past_origin_depth_limit_is_reported)
{
    auto const [antiderivative, receipt] = build(onset_t{1e12});

    EXPECT_TRUE(receipt.refinement_limited);
    EXPECT_EQ(receipt.segment_count, construction::origin_allowance_t<scalar_t>::depth_limit + 1);
}

// intervals away from 0 meet their tolerance, so only the chain that touches 0 uses up its depth
TEST_F(origin_allowance_integration_test_t, unbounded_onset_is_reported)
{
    auto const [antiderivative, receipt] = build([](scalar_t x) { return x > 0 ? -1 / std::sqrt(x) : -0x1p600; });

    EXPECT_TRUE(receipt.refinement_limited);
}

struct antiderivative_factory_cache_builder_integration_test_t : Test
{
    using scalar_t = float_t;
    using builder_t = antiderivative_cache_builder_t<scalar_t, compensated_accumulator_t<scalar_t>>;

    struct mock_cache_builder_factory_t
    {
        virtual ~mock_cache_builder_factory_t() = default;
        MOCK_METHOD(builder_t, create, (scalar_t), (const));
    };
    StrictMock<mock_cache_builder_factory_t> mock_cache_builder_factory;

    struct cache_builder_factory_t
    {
        mock_cache_builder_factory_t& mock;
        auto operator()(scalar_t first_query) const -> builder_t { return mock.create(first_query); }
    };

    using factory_t = quadrature::antiderivative_factory_t<scalar_t, cache_builder_factory_t>;
    using monotone_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t, cache_builder_factory_t>;
    static_assert(!std::default_initializable<factory_t>);
    static_assert(!std::default_initializable<monotone_factory_t>);
};

TEST_F(antiderivative_factory_cache_builder_integration_test_t, uses_supplied_cache_builder_factory)
{
    auto const factory = factory_t{cache_builder_factory_t{mock_cache_builder_factory}};
    EXPECT_CALL(mock_cache_builder_factory, create(0.0)).WillOnce(Return(builder_t{}));

    auto const result = factory([](scalar_t) { return scalar_t{3}; }, 4.0, 1e-10);

    EXPECT_NEAR(result.antiderivative(4.0), 12.0, 1e-10);
}

TEST_F(antiderivative_factory_cache_builder_integration_test_t, monotone_factory_uses_supplied_cache_builder_factory)
{
    auto const factory = monotone_factory_t{cache_builder_factory_t{mock_cache_builder_factory}};
    EXPECT_CALL(mock_cache_builder_factory, create(0.0)).WillOnce(Return(builder_t{}));

    auto const result = factory([](scalar_t) { return scalar_t{3}; }, 4.0, 1e-10, 1e-10);

    EXPECT_NEAR(result.antiderivative(4.0), 12.0, 1e-10);
}

} // namespace
} // namespace crv::quadrature::construction
