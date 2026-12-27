// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "adaptive_integrator.hpp"
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cstddef>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <stdexcept>

namespace crv::quadrature::construction {
namespace {

struct quadrature_adaptive_integrator_test_t : Test
{
    using scalar_t = float_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using rule_t = rules::gauss_kronrod_t<scalar_t>;
    using stack_t = std::vector<segment_t>;
    using critical_points_t = std::vector<scalar_t>;
    using cache_t = quadrature::antiderivative_cache_t<scalar_t>;

    static constexpr auto integrand = [](scalar_t x) static noexcept -> scalar_t { return x * x; };
    using integrand_t = decltype(integrand);

    struct integral_t
    {
        using scalar_t = quadrature_adaptive_integrator_test_t::scalar_t;

        integrand_t integrand;
        rule_t rule;

        auto operator==(integral_t const&) const noexcept -> bool = default;
    };

    struct cache_builder_result_t
    {
        cache_t cache;
        scalar_t achieved_error;
        scalar_t max_error;
        bool refinement_limited;
        std::optional<mean_error_t<scalar_t>> limited_mean_error;
    };

    struct mock_cache_builder_t
    {
        virtual ~mock_cache_builder_t() = default;

        MOCK_METHOD(cache_builder_result_t, finalize, (), (noexcept));
    };
    StrictMock<mock_cache_builder_t> mock_cache_builder;

    struct cache_builder_t
    {
        using result_t = cache_builder_result_t;

        mock_cache_builder_t* mock = nullptr;

        auto finalize() && noexcept -> result_t { return mock->finalize(); }
    };

    struct mock_cache_builder_factory_t
    {
        virtual ~mock_cache_builder_factory_t() = default;

        MOCK_METHOD(void, call, (scalar_t first_query), (const));
    };
    StrictMock<mock_cache_builder_factory_t> mock_cache_builder_factory;

    struct cache_builder_factory_t
    {
        mock_cache_builder_factory_t* factory = nullptr;
        mock_cache_builder_t* builder = nullptr;

        auto operator()(scalar_t first_query) const -> cache_builder_t
        {
            factory->call(first_query);
            return {.mock = builder};
        }
    };

    struct mock_subdivider_t
    {
        virtual ~mock_subdivider_t() = default;

        MOCK_METHOD(void, run,
            (stack_t & stack, integral_t const& integral, mock_cache_builder_t& cache_builder, int_t depth_limit),
            (const));
        MOCK_METHOD(void, run_monotone,
            (stack_t & stack, integral_t const& integral, mock_cache_builder_t& cache_builder, int_t depth_limit,
                scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance),
            (const));
    };
    StrictMock<mock_subdivider_t> mock_subdivider;

    struct subdivider_t
    {
        using segment_t = quadrature_adaptive_integrator_test_t::segment_t;
        mock_subdivider_t* mock = nullptr;

        auto run(stack_t& stack, integral_t const& integral, cache_builder_t& cache_builder, int_t depth_limit) const
            -> void
        {
            mock->run(stack, integral, *cache_builder.mock, depth_limit);
        }

        auto run(stack_t& stack, integral_t const& integral, cache_builder_t& cache_builder, int_t depth_limit,
            scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> void
        {
            mock->run_monotone(stack, integral, *cache_builder.mock, depth_limit, mean_tolerance, origin_allowance);
        }
    };

    struct mock_stack_seeder_t
    {
        virtual ~mock_stack_seeder_t() = default;

        MOCK_METHOD(void, seed,
            (stack_t & stack, integral_t const& integral, scalar_t domain_end, scalar_t global_tolerance,
                critical_points_t const& critical_points),
            (const));
    };
    StrictMock<mock_stack_seeder_t> mock_stack_seeder;

    struct stack_seeder_t
    {
        mock_stack_seeder_t* mock = nullptr;

        auto seed(stack_t& stack, integral_t const& integral, scalar_t domain_end, scalar_t global_tolerance,
            critical_points_t const& critical_points) const -> void
        {
            mock->seed(stack, integral, domain_end, global_tolerance, critical_points);
        }
    };

    static constexpr auto tolerance = scalar_t{1e-12};
    static constexpr auto depth_limit = int_t{64};
    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto integral = integral_t{integrand, rule_t{}};
    static constexpr auto achieved_error = scalar_t{1e-13};
    static constexpr auto max_error = scalar_t{5e-14};
    static constexpr auto limited_mean_error = mean_error_t<scalar_t>{.error = 2e-14, .coordinate = 7};
    static constexpr auto origin_allowance = origin_allowance_t<scalar_t>{.first_query = 0x1p-52};

    using sut_t = adaptive_integrator_t<scalar_t, cache_builder_factory_t, subdivider_t, stack_seeder_t>;
    sut_t sut{cache_builder_factory_t{.factory = &mock_cache_builder_factory, .builder = &mock_cache_builder},
        subdivider_t{&mock_subdivider}, stack_seeder_t{&mock_stack_seeder}};

    auto expect_integration(critical_points_t const& critical_points, std::size_t min_stack_capacity = 0,
        std::optional<scalar_t> mean_tolerance = std::nullopt) -> void
    {
        auto const seq = InSequence{};
        EXPECT_CALL(mock_cache_builder_factory, call(mean_tolerance ? *origin_allowance.first_query : scalar_t{0}));
        EXPECT_CALL(mock_stack_seeder,
            seed(AllOf(IsEmpty(),
                     ResultOf([](stack_t const& stack) { return stack.capacity(); }, Ge(min_stack_capacity))),
                integral, domain_end, tolerance, critical_points));
        if (mean_tolerance)
        {
            EXPECT_CALL(mock_subdivider,
                run_monotone(_, integral, Ref(mock_cache_builder), depth_limit, *mean_tolerance, origin_allowance));
        }
        else EXPECT_CALL(mock_subdivider, run(_, integral, Ref(mock_cache_builder), depth_limit));
        EXPECT_CALL(mock_cache_builder, finalize())
            .WillOnce(Return(cache_builder_result_t{
                .cache = cache_t{{scalar_t{0}, domain_end}, {scalar_t{0}, scalar_t{1}}},
                .achieved_error = achieved_error,
                .max_error = max_error,
                .refinement_limited = false,
                .limited_mean_error = limited_mean_error,
            }));
    }
};

TEST_F(quadrature_adaptive_integrator_test_t, orchestrates_dependencies_through_production_operator)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    expect_integration(critical_points);

    auto const result = sut(integral, domain_end, tolerance, depth_limit, critical_points);

    EXPECT_EQ(result.cache.domain_end(), domain_end);
}

TEST_F(quadrature_adaptive_integrator_test_t,
    forwards_mean_tolerance_and_origin_allowance_without_replacing_integral_tolerance)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    auto const mean_tolerance = scalar_t{1e-10};
    expect_integration(critical_points, 0, mean_tolerance);

    auto const result
        = sut(integral, domain_end, tolerance, depth_limit, critical_points, mean_tolerance, origin_allowance);
    EXPECT_EQ(result.receipt.requested_tolerance, tolerance);
}

TEST_F(quadrature_adaptive_integrator_test_t, receipt_retains_requested_tolerance)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    expect_integration(critical_points);

    auto const result = sut(integral, domain_end, tolerance, depth_limit, critical_points);

    EXPECT_EQ(result.receipt.requested_tolerance, tolerance);
}

TEST_F(quadrature_adaptive_integrator_test_t, receipt_retains_limited_mean_error)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    expect_integration(critical_points);

    auto const result = sut(integral, domain_end, tolerance, depth_limit, critical_points);

    EXPECT_EQ(result.receipt.limited_mean_error, limited_mean_error);
}

TEST_F(quadrature_adaptive_integrator_test_t, receipt_retains_segment_count)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    expect_integration(critical_points);

    auto const result = sut(integral, domain_end, tolerance, depth_limit, critical_points);

    EXPECT_EQ(result.receipt.segment_count, int_t{1});
}

TEST_F(quadrature_adaptive_integrator_test_t, rejected_partition_stops_before_subdivision)
{
    using error_t = partition_error_t<scalar_t>;
    auto const error = error_t{
        .reason = partition_error_reason_t::critical_point_outside_domain, .index = 1, .coordinate = scalar_t{512}};
    EXPECT_CALL(mock_cache_builder_factory, call(0.0));
    EXPECT_CALL(mock_stack_seeder, seed).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT(
        [&] { static_cast<void>(sut(integral, domain_end, tolerance, depth_limit, critical_points_t{1, 512})); },
        throws_diagnostic<error_t>(error));
}

// the strict builder also proves that the interrupted cache is never finalized
TEST_F(quadrature_adaptive_integrator_test_t, rejected_segment_publishes_nothing_and_next_integration_succeeds)
{
    using error_t = antiderivative_cache_error_t<scalar_t>;
    auto const critical_points = critical_points_t{1.0};
    auto const error = error_t{
        .reason = antiderivative_cache_error_reason_t::area_total_not_finite, .left = scalar_t{1}, .right = domain_end};
    constexpr auto grown_capacity = std::size_t{128};
    EXPECT_CALL(mock_cache_builder_factory, call(0.0));
    EXPECT_CALL(mock_stack_seeder, seed(IsEmpty(), integral, domain_end, tolerance, critical_points))
        .WillOnce([](stack_t& stack, auto const&, scalar_t, scalar_t, auto const&) {
            stack.reserve(grown_capacity);
            stack.push_back(segment_t{.left = 1.0,
                .right = 3.0,
                .coarse_integral = 6.0,
                .tolerance = 0.5,
                .depth = 0,
                .samples = {{2.0, 3.0}}});
        });
    EXPECT_CALL(mock_subdivider, run).WillOnce(throw_diagnostic_t{error});
    EXPECT_THAT([&] { static_cast<void>(sut(integral, domain_end, tolerance, depth_limit, critical_points)); },
        throws_diagnostic<error_t>(error));

    expect_integration(critical_points, grown_capacity);
    EXPECT_EQ(
        sut(integral, domain_end, tolerance, depth_limit, critical_points).receipt.achieved_error, achieved_error);
}

// --------------------------------------------------------------------------------------------------------------------
// argument admission
// --------------------------------------------------------------------------------------------------------------------

struct invalid_argument_case_t
{
    char const* name;
    float_t tolerance;
    int_t depth_limit;
    adaptive_argument_error_reason_t reason;
};

struct quadrature_adaptive_integrator_invalid_argument_test_t : quadrature_adaptive_integrator_test_t,
                                                                WithParamInterface<invalid_argument_case_t>
{};

// the strict mocks also prove that nothing is seeded, refined, or published
TEST_P(quadrature_adaptive_integrator_invalid_argument_test_t, reports_reason_before_using_dependencies)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    auto const& param = GetParam();

    EXPECT_THAT(
        [&] { static_cast<void>(sut(integral, domain_end, param.tolerance, param.depth_limit, critical_points_t{})); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, param.reason),
            Field(&error_t::tolerance, NanSensitiveDoubleEq(param.tolerance)),
            Field(&error_t::depth_limit, param.depth_limit))));
}

TEST_P(quadrature_adaptive_integrator_invalid_argument_test_t, next_valid_integration_succeeds)
{
    auto const critical_points = critical_points_t{0.25, 0.33, 1.0};
    auto const& param = GetParam();
    ASSERT_ANY_THROW(static_cast<void>(sut(integral, domain_end, param.tolerance, param.depth_limit, critical_points)));

    expect_integration(critical_points);
    EXPECT_EQ(
        sut(integral, domain_end, tolerance, depth_limit, critical_points).receipt.requested_tolerance, tolerance);
}

using limits_t = std::numeric_limits<float_t>;
invalid_argument_case_t const invalid_argument_cases[] = {
    {"nan_tolerance", limits_t::quiet_NaN(), 64, adaptive_argument_error_reason_t::tolerance_not_finite},
    {"positive_infinite_tolerance", limits_t::infinity(), 64, adaptive_argument_error_reason_t::tolerance_not_finite},
    {"negative_infinite_tolerance", -limits_t::infinity(), 64, adaptive_argument_error_reason_t::tolerance_not_finite},
    {"zero_tolerance", 0.0, 64, adaptive_argument_error_reason_t::tolerance_not_positive},
    {"negative_zero_tolerance", -0.0, 64, adaptive_argument_error_reason_t::tolerance_not_positive},
    {"negative_tolerance", -limits_t::denorm_min(), 64, adaptive_argument_error_reason_t::tolerance_not_positive},
    {"negative_depth_limit", 1e-12, -1, adaptive_argument_error_reason_t::depth_limit_negative},
    {"tolerance_before_depth_limit", 0.0, -1, adaptive_argument_error_reason_t::tolerance_not_positive},
};
INSTANTIATE_TEST_SUITE_P(arguments, quadrature_adaptive_integrator_invalid_argument_test_t,
    ValuesIn(invalid_argument_cases), test_name_generator_t<invalid_argument_case_t>{});

struct valid_argument_case_t
{
    char const* name;
    float_t tolerance;
    int_t depth_limit;
};

struct quadrature_adaptive_integrator_valid_argument_test_t : quadrature_adaptive_integrator_test_t,
                                                              WithParamInterface<valid_argument_case_t>
{};

TEST_P(quadrature_adaptive_integrator_valid_argument_test_t, forwards_arguments_unchanged)
{
    auto const& param = GetParam();
    auto const seq = InSequence{};
    EXPECT_CALL(mock_cache_builder_factory, call(0.0));
    EXPECT_CALL(mock_stack_seeder, seed(_, integral, domain_end, param.tolerance, critical_points_t{}));
    EXPECT_CALL(mock_subdivider, run(_, integral, Ref(mock_cache_builder), param.depth_limit));
    EXPECT_CALL(mock_cache_builder, finalize())
        .WillOnce(Return(cache_builder_result_t{.cache = cache_t{{scalar_t{0}, domain_end}, {scalar_t{0}, scalar_t{1}}},
            .achieved_error = achieved_error,
            .max_error = max_error,
            .refinement_limited = false,
            .limited_mean_error = std::nullopt}));

    static_cast<void>(sut(integral, domain_end, param.tolerance, param.depth_limit, critical_points_t{}));
}

valid_argument_case_t const valid_argument_cases[] = {
    {"smallest_tolerance", limits_t::denorm_min(), 64},
    {"largest_tolerance", limits_t::max(), 64},
    {"zero_depth_limit", 1e-12, 0},
    {"largest_depth_limit", 1e-12, std::numeric_limits<int_t>::max()},
};
INSTANTIATE_TEST_SUITE_P(arguments, quadrature_adaptive_integrator_valid_argument_test_t,
    ValuesIn(valid_argument_cases), test_name_generator_t<valid_argument_case_t>{});

struct invalid_mean_tolerance_case_t
{
    char const* name;
    float_t value;
    adaptive_argument_error_reason_t reason;
};

struct quadrature_invalid_mean_tolerance_test_t : quadrature_adaptive_integrator_test_t,
                                                  WithParamInterface<invalid_mean_tolerance_case_t>
{};

TEST_P(quadrature_invalid_mean_tolerance_test_t, reports_invalid_mean_tolerance_before_using_dependencies)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    auto const param = GetParam();
    EXPECT_THAT(
        [&] {
            static_cast<void>(sut(integral, domain_end, tolerance, depth_limit, critical_points_t{}, param.value,
                origin_allowance_t<scalar_t>{}));
        },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, param.reason), Field(&error_t::tolerance, tolerance),
            Field(&error_t::depth_limit, depth_limit),
            Field(&error_t::mean_tolerance, Optional(NanSensitiveDoubleEq(param.value))))));
}

invalid_mean_tolerance_case_t const invalid_mean_tolerance_cases[] = {
    {"nan", limits_t::quiet_NaN(), adaptive_argument_error_reason_t::mean_tolerance_not_finite},
    {"positive_infinity", limits_t::infinity(), adaptive_argument_error_reason_t::mean_tolerance_not_finite},
    {"negative_infinity", -limits_t::infinity(), adaptive_argument_error_reason_t::mean_tolerance_not_finite},
    {"zero", 0.0, adaptive_argument_error_reason_t::mean_tolerance_not_positive},
    {"negative_zero", -0.0, adaptive_argument_error_reason_t::mean_tolerance_not_positive},
    {"negative", -0.5, adaptive_argument_error_reason_t::mean_tolerance_not_positive},
};

INSTANTIATE_TEST_SUITE_P(arguments, quadrature_invalid_mean_tolerance_test_t, ValuesIn(invalid_mean_tolerance_cases),
    test_name_generator_t<invalid_mean_tolerance_case_t>{});

struct invalid_first_query_case_t
{
    char const* name;
    float_t value;
    adaptive_argument_error_reason_t reason;
};

struct quadrature_invalid_first_query_test_t : quadrature_adaptive_integrator_test_t,
                                               WithParamInterface<invalid_first_query_case_t>
{
    static constexpr auto mean_tolerance = scalar_t{1e-10};
};

TEST_P(quadrature_invalid_first_query_test_t, reports_invalid_first_query_before_using_dependencies)
{
    using error_t = adaptive_argument_error_t<scalar_t>;
    auto const param = GetParam();
    auto const invalid_allowance = origin_allowance_t<scalar_t>{.first_query = param.value};
    EXPECT_THAT(
        [&] {
            static_cast<void>(sut(
                integral, domain_end, tolerance, depth_limit, critical_points_t{}, mean_tolerance, invalid_allowance));
        },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, param.reason), Field(&error_t::tolerance, tolerance),
            Field(&error_t::depth_limit, depth_limit), Field(&error_t::mean_tolerance, Optional(mean_tolerance)),
            Field(&error_t::first_query, Optional(NanSensitiveDoubleEq(param.value))))));
}

invalid_first_query_case_t const invalid_first_query_cases[] = {
    {"nan", limits_t::quiet_NaN(), adaptive_argument_error_reason_t::first_query_not_finite},
    {"positive_infinity", limits_t::infinity(), adaptive_argument_error_reason_t::first_query_not_finite},
    {"negative_infinity", -limits_t::infinity(), adaptive_argument_error_reason_t::first_query_not_finite},
    {"zero", 0.0, adaptive_argument_error_reason_t::first_query_not_positive},
    {"negative_zero", -0.0, adaptive_argument_error_reason_t::first_query_not_positive},
    {"negative", -0.5, adaptive_argument_error_reason_t::first_query_not_positive},
    {"domain_end", 256.0, adaptive_argument_error_reason_t::first_query_outside_domain},
    {"past_domain_end", 512.0, adaptive_argument_error_reason_t::first_query_outside_domain},
};

INSTANTIATE_TEST_SUITE_P(arguments, quadrature_invalid_first_query_test_t, ValuesIn(invalid_first_query_cases),
    test_name_generator_t<invalid_first_query_case_t>{});

// an unusable domain end is the partition's error, whatever the first query is
TEST_F(quadrature_adaptive_integrator_test_t, leaves_invalid_domain_end_to_partition_admission)
{
    auto const seq = InSequence{};
    EXPECT_CALL(mock_cache_builder_factory, call(*origin_allowance.first_query));
    EXPECT_CALL(mock_stack_seeder, seed(_, integral, 0.0, tolerance, critical_points_t{}))
        .WillOnce(Throw(std::runtime_error{"invalid partition"}));

    EXPECT_THROW(
        static_cast<void>(sut(integral, 0.0, tolerance, depth_limit, critical_points_t{}, 1e-10, origin_allowance)),
        std::runtime_error);
}

} // namespace
} // namespace crv::quadrature::construction
