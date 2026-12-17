// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "antiderivative.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <format>
#include <gmock/gmock.h>
#include <limits>
#include <tuple>

namespace crv::quadrature {
namespace {

// ====================================================================================================================
// antiderivative_t
// ====================================================================================================================

struct quadrature_antiderivative_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = jet_t<scalar_t>;

    struct mock_integral_t
    {
        MOCK_METHOD(scalar_t, integrate, (scalar_t left, scalar_t right), (const));
        MOCK_METHOD(scalar_t, average, (scalar_t left, scalar_t right), (const));
        MOCK_METHOD(scalar_t, evaluate_integrand, (scalar_t x), (const));
        virtual ~mock_integral_t() = default;
    };
    StrictMock<mock_integral_t> mock_integral;

    struct integral_t
    {
        using scalar_t = float_t;

        mock_integral_t* mock = nullptr;

        auto integrate(scalar_t left, scalar_t right) const -> scalar_t { return mock->integrate(left, right); }

        auto average(scalar_t left, scalar_t right) const -> scalar_t { return mock->average(left, right); }

        auto evaluate_integrand(scalar_t x) const -> scalar_t { return mock->evaluate_integrand(x); }
    };

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{79};

    using sut_t = antiderivative_t<integral_t>;

    static constexpr auto expected_residual = 0.3174;
    static constexpr auto expected_derivative = 1.7213;
    static constexpr auto input_tangent = 2.1;

    auto test_call(sut_t const& sut, scalar_t x, scalar_t expected_left, scalar_t expected_sum) const -> void
    {
        EXPECT_CALL(mock_integral, integrate(expected_left, x)).WillOnce(Return(expected_residual));

        EXPECT_EQ(expected_sum + expected_residual, sut(x));
    }

    auto test_call(sut_t const& sut, jet_t x, scalar_t expected_left, scalar_t expected_sum) const -> void
    {
        EXPECT_CALL(mock_integral, integrate(expected_left, primal(x))).WillOnce(Return(expected_residual));
        EXPECT_CALL(mock_integral, evaluate_integrand(primal(x))).WillOnce(Return(expected_derivative));

        EXPECT_EQ((jet_t{expected_sum + expected_residual, expected_derivative * tangent(x)}), sut(x));
    }
};

// --------------------------------------------------------------------------------------------------------------------
// small cache
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_antiderivative_test_small_cache_t : quadrature_antiderivative_test_t
{
    sut_t sut{
        integral_t{&mock_integral},
        antiderivative_cache_t<scalar_t>{{0.0, 1.0, 2.0, 3.0}, {0.0, 2.5, 5.0, 8.5}},
    };

    auto test_call(auto x, scalar_t expected_left, scalar_t expected_sum) const -> void
    {
        quadrature_antiderivative_test_t::test_call(sut, x, expected_left, expected_sum);
    }
};

TEST_F(quadrature_antiderivative_test_small_cache_t, domain_end)
{
    EXPECT_EQ(3.0, sut.domain_end());
}

TEST_F(quadrature_antiderivative_test_small_cache_t, segment_count)
{
    EXPECT_EQ(3, sut.segment_count());
}

TEST_F(quadrature_antiderivative_test_small_cache_t, derivative_evaluates_retained_integrand)
{
    auto const x = 1.25;
    EXPECT_CALL(mock_integral, evaluate_integrand(x)).WillOnce(Return(expected_derivative));
    EXPECT_EQ(expected_derivative, sut.derivative(x));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, mean_integrand_at_origin_is_integrand)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(0.0)).WillOnce(Return(expected_derivative));
    EXPECT_EQ(expected_derivative, sut.mean_integrand(0.0));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, mean_integrand_in_first_interval_is_direct_residual_mean)
{
    auto const x = 0.5;
    auto const residual_mean = 1.75;
    EXPECT_CALL(mock_integral, average(0.0, x)).WillOnce(Return(residual_mean));
    EXPECT_EQ(residual_mean, sut.mean_integrand(x));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, mean_integrand_on_cache_boundary_uses_cached_prefix)
{
    EXPECT_DOUBLE_EQ(2.5, sut.mean_integrand(1.0));
}

TEST_F(
    quadrature_antiderivative_test_small_cache_t, mean_integrand_immediately_after_boundary_blends_prefix_and_residual)
{
    auto const x = std::nextafter(1.0, 2.0);
    auto const residual_mean = 7.0;
    EXPECT_CALL(mock_integral, average(1.0, x)).WillOnce(Return(residual_mean));

    auto const expected = residual_mean + (1.0 / x) * (2.5 - residual_mean);
    EXPECT_DOUBLE_EQ(expected, sut.mean_integrand(x));
}

TEST_F(
    quadrature_antiderivative_test_small_cache_t, mean_integrand_in_later_interval_blends_cached_prefix_and_local_mean)
{
    auto const x = 1.5;
    auto const residual_mean = 4.0;
    EXPECT_CALL(mock_integral, average(1.0, x)).WillOnce(Return(residual_mean));

    auto const expected = residual_mean + (1.0 / x) * (2.5 - residual_mean);
    EXPECT_DOUBLE_EQ(expected, sut.mean_integrand(x));
}

// test left edge of the domain with scalar
TEST_F(quadrature_antiderivative_test_small_cache_t, domain_min_scalar)
{
    test_call(0.0, 0.0, 0.0);
}

// test left edge of the domain with jet
TEST_F(quadrature_antiderivative_test_small_cache_t, domain_min_jet)
{
    test_call(jet_t{0.0, input_tangent}, 0.0, 0.0);
}

// tests point inside first segment with scalar, 0.0 <= x < 1.0
TEST_F(quadrature_antiderivative_test_small_cache_t, first_segment_scalar)
{
    test_call(0.5, 0.0, 0.0);
}

// tests point inside first segment with jet, 0.0 <= x < 1.0
TEST_F(quadrature_antiderivative_test_small_cache_t, first_segment_jet)
{
    test_call(jet_t{0.5, input_tangent}, 0.0, 0.0);
}

// tests point exactly on first boundary with scalar
TEST_F(quadrature_antiderivative_test_small_cache_t, first_boundary_scalar)
{
    test_call(1.0, 1.0, 2.5);
}

// tests point exactly on first boundary with jet
TEST_F(quadrature_antiderivative_test_small_cache_t, first_boundary_jet)
{
    test_call(jet_t{1.0, input_tangent}, 1.0, 2.5);
}

// test point inside a middle interval with scalar, 1.0 < x < 2.0
TEST_F(quadrature_antiderivative_test_small_cache_t, middle_interval_scalar)
{
    test_call(1.5, 1.0, 2.5);
}

// test point inside a middle interval with scalar, 1.0 < x < 2.0
TEST_F(quadrature_antiderivative_test_small_cache_t, middle_interval_jet)
{
    test_call(jet_t{1.5, input_tangent}, 1.0, 2.5);
}

// test right edge of the domain wsith scalar
TEST_F(quadrature_antiderivative_test_small_cache_t, domain_end_scalar)
{
    test_call(3.0, 3.0, 8.5);
}

// test right edge of the domain wsith jet
TEST_F(quadrature_antiderivative_test_small_cache_t, domain_end_jet)
{
    test_call(jet_t{3.0, input_tangent}, 3.0, 8.5);
}

// --------------------------------------------------------------------------------------------------------------------
// dependency exceptions
// --------------------------------------------------------------------------------------------------------------------

TEST_F(quadrature_antiderivative_test_small_cache_t, scalar_residual_exception)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.25)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(1.25); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, jet_residual_exception)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.25)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(jet_t{1.25, input_tangent}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, jet_derivative_exception)
{
    InSequence sequence;
    EXPECT_CALL(mock_integral, integrate(1.0, 1.25)).WillOnce(Return(expected_residual));
    EXPECT_CALL(mock_integral, evaluate_integrand(1.25)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(jet_t{1.25, input_tangent}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, derivative_exception)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(1.25)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.derivative(1.25); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, origin_mean_exception)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(0.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.mean_integrand(0.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, first_interval_mean_exception)
{
    EXPECT_CALL(mock_integral, average(0.0, 0.5)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.mean_integrand(0.5); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, prefixed_mean_exception)
{
    EXPECT_CALL(mock_integral, average(1.0, 1.25)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.mean_integrand(1.25); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_antiderivative_test_small_cache_t, scalar_cache_boundary_still_evaluates_residual)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(1.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

// --------------------------------------------------------------------------------------------------------------------
// minimal cache
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_antiderivative_test_minimal_cache_t : quadrature_antiderivative_test_t
{
    sut_t sut{
        integral_t{&mock_integral},
        antiderivative_cache_t<scalar_t>{{0.0, 1.5}, {0.0, 3.0}},
    };

    auto test_call(auto x, scalar_t expected_left, scalar_t expected_sum) const -> void
    {
        quadrature_antiderivative_test_t::test_call(sut, x, expected_left, expected_sum);
    }
};

TEST_F(quadrature_antiderivative_test_minimal_cache_t, segment_count)
{
    EXPECT_EQ(1, sut.segment_count());
}

// test left edge of the domain with scalar
TEST_F(quadrature_antiderivative_test_minimal_cache_t, domain_min_scalar)
{
    test_call(0.0, 0.0, 0.0);
}

// test left edge of the domain with jet
TEST_F(quadrature_antiderivative_test_minimal_cache_t, domain_min_jet)
{
    test_call(jet_t{0.0, input_tangent}, 0.0, 0.0);
}

// test interior with scalar
TEST_F(quadrature_antiderivative_test_minimal_cache_t, interior_scalar)
{
    test_call(0.75, 0.0, 0.0);
}

// test interior with jet
TEST_F(quadrature_antiderivative_test_minimal_cache_t, interior_jet)
{
    test_call(jet_t{0.75, input_tangent}, 0.0, 0.0);
}

// test right edge of the domain with scalar
TEST_F(quadrature_antiderivative_test_minimal_cache_t, domain_end_scalar)
{
    test_call(1.5, 1.5, 3.0);
}

// test right edge of the domain with jet
TEST_F(quadrature_antiderivative_test_minimal_cache_t, domain_end_jet)
{
    test_call(jet_t{1.5, input_tangent}, 1.5, 3.0);
}

// --------------------------------------------------------------------------------------------------------------------
// origin-only cache
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_antiderivative_test_origin_cache_t : quadrature_antiderivative_test_t
{
    sut_t sut{integral_t{&mock_integral}, antiderivative_cache_t<scalar_t>{{0.0}, {0.0}}};
};

TEST_F(quadrature_antiderivative_test_origin_cache_t, evaluates_origin)
{
    EXPECT_CALL(mock_integral, integrate(0.0, 0.0)).WillOnce(Return(0.0));
    EXPECT_EQ(0.0, sut(0.0));
}

TEST_F(quadrature_antiderivative_test_origin_cache_t, mean_at_origin_is_integrand)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(0.0)).WillOnce(Return(expected_derivative));
    EXPECT_EQ(expected_derivative, sut.mean_integrand(0.0));
}

TEST_F(quadrature_antiderivative_test_origin_cache_t, rejects_smallest_positive_coordinate)
{
    using error_t = antiderivative_error_t<scalar_t>;
    auto const x = std::numeric_limits<scalar_t>::denorm_min();
    EXPECT_THAT([&] { sut(x); },
        throws_diagnostic<error_t>(error_t{.reason = antiderivative_error_reason_t::coordinate_outside_domain,
            .operation = antiderivative_operation_t::integral,
            .coordinate = x}));
}

// --------------------------------------------------------------------------------------------------------------------
// argument admission
// --------------------------------------------------------------------------------------------------------------------

struct invalid_coordinate_case_t
{
    char const* name;
    float_t coordinate;
    antiderivative_error_reason_t reason;
};

using invalid_query_case_t = std::tuple<antiderivative_operation_t, invalid_coordinate_case_t>;

struct quadrature_antiderivative_invalid_coordinate_test_t : quadrature_antiderivative_test_small_cache_t,
                                                             WithParamInterface<invalid_query_case_t>
{
    using error_t = antiderivative_error_t<scalar_t>;

    antiderivative_operation_t const operation = std::get<0>(GetParam());
    scalar_t const x = std::get<1>(GetParam()).coordinate;

    auto query() const -> void
    {
        using enum antiderivative_operation_t;
        switch (operation)
        {
            case integral: sut(x); return;
            case jet: sut(jet_t{x, input_tangent}); return;
            case derivative: sut.derivative(x); return;
            case mean: sut.mean_integrand(x); return;
        }
    }
};

// the strict mock also proves that neither the rule nor the integrand sees the coordinate
TEST_P(quadrature_antiderivative_invalid_coordinate_test_t, reports_reason_before_evaluating)
{
    EXPECT_THAT([&] { query(); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, std::get<1>(GetParam()).reason),
            Field(&error_t::operation, operation), Field(&error_t::coordinate, NanSensitiveDoubleEq(x)))));
}

using limits_t = std::numeric_limits<float_t>;
antiderivative_operation_t const operations[] = {antiderivative_operation_t::integral, antiderivative_operation_t::jet,
    antiderivative_operation_t::derivative, antiderivative_operation_t::mean};
invalid_coordinate_case_t const invalid_coordinate_cases[] = {
    {"nan", limits_t::quiet_NaN(), antiderivative_error_reason_t::coordinate_not_finite},
    {"positive_infinity", limits_t::infinity(), antiderivative_error_reason_t::coordinate_not_finite},
    {"negative_infinity", -limits_t::infinity(), antiderivative_error_reason_t::coordinate_not_finite},
    {"just_below_domain", -limits_t::denorm_min(), antiderivative_error_reason_t::coordinate_outside_domain},
    {"just_above_domain", std::nextafter(3.0, 4.0), antiderivative_error_reason_t::coordinate_outside_domain},
};
INSTANTIATE_TEST_SUITE_P(coordinates, quadrature_antiderivative_invalid_coordinate_test_t,
    Combine(ValuesIn(operations), ValuesIn(invalid_coordinate_cases)),
    [](TestParamInfo<invalid_query_case_t> const& info) {
        return std::format("{}_{}", operation_name(std::get<0>(info.param)), std::get<1>(info.param).name);
    });

struct quadrature_antiderivative_invalid_tangent_test_t : quadrature_antiderivative_test_small_cache_t,
                                                          WithParamInterface<float_t>
{};

TEST_P(quadrature_antiderivative_invalid_tangent_test_t, reports_reason_before_evaluating)
{
    using error_t = antiderivative_error_t<scalar_t>;
    EXPECT_THAT([&] { sut(jet_t{1.5, GetParam()}); },
        throws_diagnostic<error_t>(error_t{.reason = antiderivative_error_reason_t::input_tangent_not_finite,
            .operation = antiderivative_operation_t::jet,
            .coordinate = 1.5}));
}

INSTANTIATE_TEST_SUITE_P(tangents, quadrature_antiderivative_invalid_tangent_test_t,
    Values(limits_t::quiet_NaN(), limits_t::infinity(), -limits_t::infinity()));

// --------------------------------------------------------------------------------------------------------------------
// arithmetic
//
// The cache holds only finite values, but they are large enough, and one boundary small enough, for queries to
// overflow.
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_antiderivative_arithmetic_test_t : quadrature_antiderivative_test_t
{
    using error_t = antiderivative_error_t<scalar_t>;
    using operation_t = antiderivative_operation_t;
    using reason_t = antiderivative_error_reason_t;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    sut_t sut{
        integral_t{&mock_integral},
        antiderivative_cache_t<scalar_t>{
            {0.0, 0.25, 1.0, 2.0}, {0.0, 0.5 * max_value, 0.9 * max_value, -0.9 * max_value}},
    };

    static auto fails_with(reason_t reason, operation_t operation, scalar_t x)
    {
        return throws_diagnostic<error_t>(error_t{.reason = reason, .operation = operation, .coordinate = x});
    }
};

TEST_F(quadrature_antiderivative_arithmetic_test_t, scalar_rejects_overflowing_sum)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.5)).WillOnce(Return(0.2 * max_value));
    EXPECT_THAT([&] { sut(1.5); }, fails_with(reason_t::integral_not_finite, operation_t::integral, 1.5));
}

// the strict mock also proves that the integrand is not evaluated afterward
TEST_F(quadrature_antiderivative_arithmetic_test_t, jet_rejects_overflowing_sum)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.5)).WillOnce(Return(0.2 * max_value));
    EXPECT_THAT(
        [&] { sut(jet_t{1.5, input_tangent}); }, fails_with(reason_t::integral_not_finite, operation_t::jet, 1.5));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, residual_of_opposite_sign_does_not_overflow)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.5)).WillOnce(Return(-0.9 * max_value));
    EXPECT_EQ(0.0, sut(1.5));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, exact_boundary_mean_rejects_overflowing_prefix_division)
{
    EXPECT_THAT(
        [&] { sut.mean_integrand(0.25); }, fails_with(reason_t::prefix_mean_not_finite, operation_t::mean, 0.25));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, interior_mean_rejects_overflowing_prefix_division)
{
    EXPECT_CALL(mock_integral, average(0.25, 0.5)).WillOnce(Return(1.0));
    EXPECT_THAT([&] { sut.mean_integrand(0.5); }, fails_with(reason_t::prefix_mean_not_finite, operation_t::mean, 0.5));
}

// The exact mean is 0.3 of the largest scalar. Only the difference between the two means overflows.
TEST_F(quadrature_antiderivative_arithmetic_test_t, interior_mean_rejects_overflowing_difference)
{
    EXPECT_CALL(mock_integral, average(1.0, 1.5)).WillOnce(Return(-0.9 * max_value));
    EXPECT_THAT([&] { sut.mean_integrand(1.5); }, fails_with(reason_t::mean_not_finite, operation_t::mean, 1.5));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, means_of_same_sign_do_not_overflow)
{
    EXPECT_CALL(mock_integral, average(1.0, 1.5)).WillOnce(Return(0.9 * max_value));
    EXPECT_DOUBLE_EQ(0.9 * max_value, sut.mean_integrand(1.5));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, exact_boundary_mean_can_be_negative)
{
    EXPECT_DOUBLE_EQ(-0.45 * max_value, sut.mean_integrand(2.0));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, jet_rejects_overflowing_tangent)
{
    EXPECT_CALL(mock_integral, integrate(0.0, 0.125)).WillOnce(Return(1.0));
    EXPECT_CALL(mock_integral, evaluate_integrand(0.125)).WillOnce(Return(0.9 * max_value));
    EXPECT_THAT([&] { sut(jet_t{0.125, -2.0}); }, fails_with(reason_t::tangent_not_finite, operation_t::jet, 0.125));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, jet_retains_negative_tangent)
{
    EXPECT_CALL(mock_integral, integrate(0.0, 0.125)).WillOnce(Return(-1.0));
    EXPECT_CALL(mock_integral, evaluate_integrand(0.125)).WillOnce(Return(-3.0));
    EXPECT_EQ((jet_t{-1.0, -6.0}), sut(jet_t{0.125, 2.0}));
}

TEST_F(quadrature_antiderivative_arithmetic_test_t, jet_retains_zero_tangent)
{
    EXPECT_CALL(mock_integral, integrate(0.0, 0.125)).WillOnce(Return(1.0));
    EXPECT_CALL(mock_integral, evaluate_integrand(0.125)).WillOnce(Return(0.9 * max_value));
    EXPECT_EQ((jet_t{1.0, 0.0}), sut(jet_t{0.125, 0.0}));
}

// A substituted rule or integrand need not check its own results.
struct quadrature_antiderivative_invalid_dependency_test_t : quadrature_antiderivative_arithmetic_test_t,
                                                             WithParamInterface<float_t>
{
    scalar_t const invalid = GetParam();
};

TEST_P(quadrature_antiderivative_invalid_dependency_test_t, scalar_rejects_residual)
{
    EXPECT_CALL(mock_integral, integrate(1.0, 1.5)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut(1.5); }, fails_with(reason_t::integral_not_finite, operation_t::integral, 1.5));
}

TEST_P(quadrature_antiderivative_invalid_dependency_test_t, first_interval_mean_rejects_residual_mean)
{
    EXPECT_CALL(mock_integral, average(0.0, 0.125)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut.mean_integrand(0.125); }, fails_with(reason_t::mean_not_finite, operation_t::mean, 0.125));
}

TEST_P(quadrature_antiderivative_invalid_dependency_test_t, later_mean_rejects_residual_mean)
{
    EXPECT_CALL(mock_integral, average(1.0, 1.5)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut.mean_integrand(1.5); }, fails_with(reason_t::mean_not_finite, operation_t::mean, 1.5));
}

TEST_P(quadrature_antiderivative_invalid_dependency_test_t, origin_mean_rejects_integrand)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(0.0)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut.mean_integrand(0.0); }, fails_with(reason_t::integrand_not_finite, operation_t::mean, 0.0));
}

TEST_P(quadrature_antiderivative_invalid_dependency_test_t, derivative_rejects_integrand)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(1.5)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut.derivative(1.5); }, fails_with(reason_t::integrand_not_finite, operation_t::derivative, 1.5));
}

// the product alone would blame the tangent
TEST_P(quadrature_antiderivative_invalid_dependency_test_t, zero_tangent_does_not_hide_integrand)
{
    EXPECT_CALL(mock_integral, integrate(0.0, 0.125)).WillOnce(Return(1.0));
    EXPECT_CALL(mock_integral, evaluate_integrand(0.125)).WillOnce(Return(invalid));
    EXPECT_THAT([&] { sut(jet_t{0.125, 0.0}); }, fails_with(reason_t::integrand_not_finite, operation_t::jet, 0.125));
}

INSTANTIATE_TEST_SUITE_P(values, quadrature_antiderivative_invalid_dependency_test_t,
    Values(limits_t::quiet_NaN(), limits_t::infinity(), -limits_t::infinity()));

// --------------------------------------------------------------------------------------------------------------------
// constant evaluation
// --------------------------------------------------------------------------------------------------------------------

constexpr auto evaluates_at_compile_time() -> bool
{
    // integrates f(x) = 2 exactly
    struct integral_t
    {
        using scalar_t = float_t;

        constexpr auto integrate(scalar_t left, scalar_t right) const -> scalar_t { return 2 * (right - left); }
        constexpr auto average(scalar_t, scalar_t) const -> scalar_t { return 2; }
        constexpr auto evaluate_integrand(scalar_t) const -> scalar_t { return 2; }
    };
    using jet_t = jet_t<float_t>;

    auto const sut
        = antiderivative_t<integral_t>{{}, antiderivative_cache_t<float_t>{{0.0, 1.0, 2.0}, {0.0, 2.0, 4.0}}};
    return sut(1.5) == 3.0 && sut(jet_t{1.5, -1.0}) == jet_t{3.0, -2.0} && sut.derivative(1.5) == 2.0
        && sut.mean_integrand(0.0) == 2.0 && sut.mean_integrand(1.0) == 2.0 && sut.mean_integrand(1.5) == 2.0;
}
static_assert(evaluates_at_compile_time());

} // namespace
} // namespace crv::quadrature
