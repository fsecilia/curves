// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_target.hpp"
#include <crv/math/abs.hpp>
#include <crv/quadrature/adaptive_integration_receipt.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <ranges>
#include <vector>

namespace crv::target {
namespace {

using scalar_t = float_t;
using jet_t = jet_t<scalar_t>;

struct fractional_power_t
{
    scalar_t alpha;

    auto operator()(scalar_t x) const noexcept -> scalar_t { return std::pow(x, alpha); }

    auto operator()(jet_t x) const noexcept -> jet_t
    {
        auto const f = std::pow(x.f, alpha);
        auto const df = alpha * std::pow(x.f, alpha - 1.0) * x.df;
        return {f, df};
    }
};

TEST(curve_target_gain_test, exposes_gain_and_transfer_identity)
{
    auto const curve = fractional_power_t{.alpha = 0.5};
    auto const target = gain_curve_target_t{curve};

    for (auto const x : std::array{0.0, 0.25, 1.0, 9.0})
    {
        auto const expected_gain = curve(x);
        EXPECT_DOUBLE_EQ(expected_gain, target.gain(x));
        EXPECT_DOUBLE_EQ(x * expected_gain, target.transfer(x));
    }
}

struct gain_curve_target_builder_test_t : Test
{
    gain_curve_target_builder_t sut;
};

TEST_F(gain_curve_target_builder_test_t, wraps_authored_gain_curve)
{
    auto const target = sut(fractional_power_t{.alpha = 0.5});
    EXPECT_DOUBLE_EQ(target.gain(4.0), 2.0);
}

TEST(curve_target_gain_test, singular_gain_derivative_at_origin_does_not_poison_transfer_jet)
{
    auto const curve = fractional_power_t{.alpha = 0.5};
    auto const target = gain_curve_target_t{curve};
    auto const input = jet_t{0.0, 3.0};

    auto const actual = target.transfer(input);

    EXPECT_DOUBLE_EQ(0.0, actual.f);
    EXPECT_DOUBLE_EQ(curve(0.0) * input.df, actual.df);
    EXPECT_FALSE(std::isnan(actual.df));
    EXPECT_TRUE(std::isfinite(actual.df));
}

TEST(curve_target_gain_test, transfer_jet_uses_product_rule_away_from_origin)
{
    auto const alpha = 0.5;
    auto const curve = fractional_power_t{.alpha = alpha};
    auto const target = gain_curve_target_t{curve};
    auto const input = jet_t{4.0, 2.5};

    auto const actual = target.transfer(input);
    auto const f = curve(input.f);
    auto const df = alpha * std::pow(input.f, alpha - 1.0);

    EXPECT_DOUBLE_EQ(input.f * f, actual.f);
    EXPECT_DOUBLE_EQ((f + input.f * df) * input.df, actual.df);
}

struct gain_curve_target_exception_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(scalar_t, evaluate_scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, evaluate_jet, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        mock_curve_t const* mock;
        auto operator()(scalar_t x) const -> scalar_t { return mock->evaluate_scalar(x); }
        auto operator()(jet_t x) const -> jet_t { return mock->evaluate_jet(x); }
    };
    gain_curve_target_t<curve_t> sut{{&mock_curve}};
};

TEST_F(gain_curve_target_exception_test_t, gain_scalar_propagates_exception)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.gain(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(gain_curve_target_exception_test_t, gain_jet_propagates_exception)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.gain(x); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(gain_curve_target_exception_test_t, transfer_scalar_propagates_exception)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(gain_curve_target_exception_test_t, positive_transfer_jet_propagates_exception_without_scalar_preflight)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(x); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(gain_curve_target_exception_test_t, positive_transfer_jet_uses_only_one_jet_evaluation)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{5.0, 7.0}));
    EXPECT_EQ(sut.transfer(x), (jet_t{15.0, 31.0}));
}

TEST_F(gain_curve_target_exception_test_t, origin_transfer_jet_propagates_scalar_exception)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(jet_t{0.0, 2.0}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(gain_curve_target_exception_test_t, origin_transfer_jet_uses_only_scalar_evaluation)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(5.0));
    EXPECT_EQ(sut.transfer(jet_t{0.0, 2.0}), (jet_t{0.0, 10.0}));
}

// --------------------------------------------------------------------------------------------------------------------
// gain target admission
// --------------------------------------------------------------------------------------------------------------------

using limits_t = std::numeric_limits<scalar_t>;
using target_error_t = curve_target_error_t<scalar_t>;
using target_reason_t = curve_target_error_reason_t;
using target_operation_t = curve_target_operation_t;

auto throws_target_error(target_reason_t reason, target_operation_t operation, scalar_t coordinate)
{
    return throws_diagnostic<target_error_t>(
        target_error_t{.reason = reason, .operation = operation, .coordinate = coordinate});
}

struct nonfinite_value_case_t
{
    char const* name;
    scalar_t value;
};

nonfinite_value_case_t const nonfinite_value_cases[] = {
    {"nan", limits_t::quiet_NaN()},
    {"positive_infinity", limits_t::infinity()},
    {"negative_infinity", -limits_t::infinity()},
};

// substitutes results that a validated curve would never return
struct gain_curve_target_nonfinite_test_t : gain_curve_target_exception_test_t,
                                            WithParamInterface<nonfinite_value_case_t>
{
    scalar_t const value = GetParam().value;
};

TEST_P(gain_curve_target_nonfinite_test_t, gain_scalar_is_rejected)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(3.0)).WillOnce(Return(value));
    EXPECT_THAT(
        [&] { sut.gain(3.0); }, throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, gain_jet_primal_is_rejected)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{value, 7.0}));
    EXPECT_THAT([&] { sut.gain(x); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain_jet, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, gain_jet_tangent_is_rejected)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{5.0, value}));
    EXPECT_THAT([&] { sut.gain(x); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::gain_jet, 3.0));
}

// the gain is at fault in the next four, not the transfer arithmetic
TEST_P(gain_curve_target_nonfinite_test_t, transfer_scalar_identifies_gain)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(3.0)).WillOnce(Return(value));
    EXPECT_THAT([&] { sut.transfer(3.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, transfer_jet_identifies_gain_primal)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{value, 7.0}));
    EXPECT_THAT([&] { sut.transfer(x); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain_jet, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, transfer_jet_identifies_gain_tangent)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{5.0, value}));
    EXPECT_THAT([&] { sut.transfer(x); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::gain_jet, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, origin_transfer_jet_identifies_gain)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(value));
    EXPECT_THAT([&] { sut.transfer(jet_t{0.0, 0.0}); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain, 0.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, origin_transfer_jet_rejects_input_tangent_before_evaluation)
{
    EXPECT_THAT([&] { sut.transfer(jet_t{0.0, value}); },
        throws_target_error(target_reason_t::input_tangent_not_finite, target_operation_t::transfer_jet, 0.0));
}

// away from the origin the curve sees the whole input, so it applies its own policy
TEST_P(gain_curve_target_nonfinite_test_t, positive_transfer_jet_presents_input_tangent_to_curve)
{
    EXPECT_CALL(mock_curve, evaluate_jet(AllOf(Field(&jet_t::f, 3.0), Field(&jet_t::df, NanSensitiveDoubleEq(value)))))
        .WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, value}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

INSTANTIATE_TEST_SUITE_P(values, gain_curve_target_nonfinite_test_t, ValuesIn(nonfinite_value_cases),
    test_name_generator_t<nonfinite_value_case_t>{});

TEST_F(gain_curve_target_exception_test_t, transfer_scalar_rejects_overflowing_product)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(4.0)).WillOnce(Return(limits_t::max() / 2.0));
    EXPECT_THAT([&] { sut.transfer(4.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::transfer, 4.0));
}

TEST_F(gain_curve_target_exception_test_t, origin_transfer_jet_rejects_overflowing_tangent)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(limits_t::max() / 2.0));
    EXPECT_THAT([&] { sut.transfer(jet_t{0.0, 4.0}); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::transfer_jet, 0.0));
}

// every input and every curve result here is finite
struct transfer_jet_overflow_case_t
{
    char const* name;
    jet_t input;
    jet_t gain;
    target_reason_t reason;
};

struct gain_curve_target_transfer_jet_overflow_test_t : gain_curve_target_exception_test_t,
                                                        WithParamInterface<transfer_jet_overflow_case_t>
{};

TEST_P(gain_curve_target_transfer_jet_overflow_test_t, reports_rejected_part)
{
    auto const x = GetParam().input;
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(GetParam().gain));
    EXPECT_THAT(
        [&] { sut.transfer(x); }, throws_target_error(GetParam().reason, target_operation_t::transfer_jet, primal(x)));
}

transfer_jet_overflow_case_t const transfer_jet_overflow_cases[] = {
    {"primal", {4.0, 1.0}, {limits_t::max() / 2.0, 0.0}, target_reason_t::primal_not_finite},
    {"negative_primal", {4.0, 1.0}, {limits_t::lowest() / 2.0, 0.0}, target_reason_t::primal_not_finite},
    {"derivative_term", {4.0, 1.0}, {1.0, limits_t::max() / 2.0}, target_reason_t::tangent_not_finite},
    {"negative_derivative_term", {4.0, 1.0}, {1.0, limits_t::lowest() / 2.0}, target_reason_t::tangent_not_finite},
    {"gain_term", {0.5, 4.0}, {limits_t::max() / 2.0, 0.0}, target_reason_t::tangent_not_finite},
    {"sum_of_finite_terms", {0.5, 1.0}, {0.75 * limits_t::max(), limits_t::max()}, target_reason_t::tangent_not_finite},
    // both terms overflow with opposite signs, so the computed tangent is NaN
    {"opposing_terms", {4.0, 16.0}, {limits_t::max() / 8.0, limits_t::lowest() / 2.0},
        target_reason_t::tangent_not_finite},
};
INSTANTIATE_TEST_SUITE_P(arithmetic, gain_curve_target_transfer_jet_overflow_test_t,
    ValuesIn(transfer_jet_overflow_cases), test_name_generator_t<transfer_jet_overflow_case_t>{});

struct finite_transfer_jet_case_t
{
    char const* name;
    jet_t input;
    jet_t gain;
    jet_t expected;
};

struct gain_curve_target_finite_transfer_jet_test_t : gain_curve_target_exception_test_t,
                                                      WithParamInterface<finite_transfer_jet_case_t>
{};

TEST_P(gain_curve_target_finite_transfer_jet_test_t, applies_product_rule)
{
    EXPECT_CALL(mock_curve, evaluate_jet(GetParam().input)).WillOnce(Return(GetParam().gain));
    EXPECT_EQ(sut.transfer(GetParam().input), GetParam().expected);
}

finite_transfer_jet_case_t const finite_transfer_jet_cases[] = {
    {"negative_gain", {3.0, 2.0}, {-5.0, 7.0}, {-15.0, 11.0}},
    {"negative_input_tangent", {3.0, -2.0}, {5.0, -7.0}, {15.0, -31.0}},
    {"zero_input_tangent", {3.0, 0.0}, {5.0, 0.0}, {15.0, 0.0}},
    {"zero_gain", {3.0, 2.0}, {0.0, 0.0}, {0.0, 0.0}},
    {"largest_finite_primal", {2.0, 0.0}, {limits_t::max() / 2.0, 0.0}, {limits_t::max(), 0.0}},
    {"largest_finite_tangent", {1.0, 1.0}, {0.0, limits_t::max()}, {0.0, limits_t::max()}},
};
INSTANTIATE_TEST_SUITE_P(values, gain_curve_target_finite_transfer_jet_test_t, ValuesIn(finite_transfer_jet_cases),
    test_name_generator_t<finite_transfer_jet_case_t>{});

struct finite_origin_transfer_case_t
{
    char const* name;
    scalar_t input_tangent;
    scalar_t gain;
    scalar_t expected_tangent;
};

struct gain_curve_target_finite_origin_test_t : gain_curve_target_exception_test_t,
                                                WithParamInterface<finite_origin_transfer_case_t>
{};

TEST_P(gain_curve_target_finite_origin_test_t, scales_input_tangent_by_gain)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(GetParam().gain));
    EXPECT_EQ(sut.transfer(jet_t{0.0, GetParam().input_tangent}), (jet_t{0.0, GetParam().expected_tangent}));
}

finite_origin_transfer_case_t const finite_origin_transfer_cases[] = {
    {"negative_gain", 2.0, -5.0, -10.0},
    {"negative_input_tangent", -2.0, 5.0, -10.0},
    {"zero_input_tangent", 0.0, 5.0, 0.0},
    {"largest_finite_gain", 1.0, limits_t::max(), limits_t::max()},
};
INSTANTIATE_TEST_SUITE_P(values, gain_curve_target_finite_origin_test_t, ValuesIn(finite_origin_transfer_cases),
    test_name_generator_t<finite_origin_transfer_case_t>{});

TEST_F(gain_curve_target_exception_test_t, gain_jet_accepts_signed_result)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_curve, evaluate_jet(x)).WillOnce(Return(jet_t{-5.0, -7.0}));
    EXPECT_EQ(sut.gain(x), (jet_t{-5.0, -7.0}));
}

// --------------------------------------------------------------------------------------------------------------------
// gain target response; the strict mock also proves that the curve is evaluated once
// --------------------------------------------------------------------------------------------------------------------

using response_t = target_response_t<scalar_t>;

TEST_F(gain_curve_target_exception_test_t, response_applies_product_rule_to_one_jet)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{5.0, 7.0}));
    EXPECT_EQ(sut.response(3.0), (response_t{.gain = 5.0, .differential_sensitivity = 26.0}));
}

TEST_F(gain_curve_target_exception_test_t, response_keeps_signs)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{5.0, -7.0}));
    EXPECT_EQ(sut.response(3.0), (response_t{.gain = 5.0, .differential_sensitivity = -16.0}));
}

TEST_F(gain_curve_target_exception_test_t, response_at_origin_is_the_limiting_gain_without_its_derivative)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(5.0));
    EXPECT_EQ(sut.response(0.0), (response_t{.gain = 5.0, .differential_sensitivity = 5.0}));
}

TEST_F(gain_curve_target_exception_test_t, response_propagates_curve_exception)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{3.0, 1.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.response(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

// x * G(x) overflows, but neither result needs it
TEST_F(gain_curve_target_exception_test_t, response_does_not_depend_on_transfer_being_finite)
{
    auto const gain = limits_t::max() / 2.0;
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{4.0, 1.0})).WillOnce(Return(jet_t{gain, 0.0}));
    EXPECT_EQ(sut.response(4.0), (response_t{.gain = gain, .differential_sensitivity = gain}));
}

TEST_F(gain_curve_target_exception_test_t, response_rejects_overflowing_slope)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{4.0, 1.0})).WillOnce(Return(jet_t{1.0, limits_t::max() / 2.0}));
    EXPECT_THAT([&] { sut.response(4.0); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::transfer_jet, 4.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, response_identifies_gain)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{value, 7.0}));
    EXPECT_THAT([&] { sut.response(3.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain_jet, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, response_identifies_gain_derivative)
{
    EXPECT_CALL(mock_curve, evaluate_jet(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{5.0, value}));
    EXPECT_THAT([&] { sut.response(3.0); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::gain_jet, 3.0));
}

TEST_P(gain_curve_target_nonfinite_test_t, response_at_origin_identifies_gain)
{
    EXPECT_CALL(mock_curve, evaluate_scalar(0.0)).WillOnce(Return(value));
    EXPECT_THAT([&] { sut.response(0.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::gain, 0.0));
}

struct fake_antiderivative_t
{
    using scalar_t = float_t;

    constexpr auto mean_integrand(scalar_t x) const noexcept -> scalar_t { return 2.0 + x; }
    constexpr auto derivative(scalar_t x) const noexcept -> scalar_t { return 3.0 + 2.0 * x; }
};

TEST(curve_target_sensitivity_test, transfer_is_reconstructed_from_conditioned_gain_and_derivative_is_integrand)
{
    auto const target = sensitivity_curve_target_t{fake_antiderivative_t{}};
    auto const x = 4.0;
    auto const input = jet_t{x, 2.5};

    EXPECT_DOUBLE_EQ(2.0 + x, target.gain(x));
    EXPECT_DOUBLE_EQ(x * target.gain(x), target.transfer(x));

    auto const actual_jet = target.transfer(input);
    EXPECT_DOUBLE_EQ(x * target.gain(x), actual_jet.f);
    EXPECT_DOUBLE_EQ((3.0 + 2.0 * x) * input.df, actual_jet.df);
}

struct sensitivity_curve_target_exception_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{79};

    struct mock_antiderivative_t
    {
        virtual ~mock_antiderivative_t() = default;
        MOCK_METHOD(scalar_t, mean_integrand, (scalar_t), (const));
        MOCK_METHOD(scalar_t, derivative, (scalar_t), (const));
    };
    StrictMock<mock_antiderivative_t> mock_antiderivative;

    struct antiderivative_t
    {
        using scalar_t = crv::float_t;
        mock_antiderivative_t const* mock;
        auto mean_integrand(scalar_t x) const -> scalar_t { return mock->mean_integrand(x); }
        auto derivative(scalar_t x) const -> scalar_t { return mock->derivative(x); }
    };
    sensitivity_curve_target_t<antiderivative_t> sut{{&mock_antiderivative}};
};

TEST_F(sensitivity_curve_target_exception_test_t, gain_propagates_mean_exception)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.gain(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(sensitivity_curve_target_exception_test_t, scalar_transfer_propagates_mean_exception)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(sensitivity_curve_target_exception_test_t, transfer_jet_propagates_mean_exception_without_derivative)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, 2.0}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(sensitivity_curve_target_exception_test_t, transfer_jet_propagates_derivative_exception)
{
    InSequence sequence;
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, 2.0}); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(sensitivity_curve_target_exception_test_t, transfer_jet_evaluates_mean_then_derivative_once_each)
{
    InSequence sequence;
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Return(7.0));
    EXPECT_EQ(sut.transfer(jet_t{3.0, 2.0}), (jet_t{15.0, 14.0}));
}

TEST_F(sensitivity_curve_target_exception_test_t, response_is_mean_and_derivative_evaluated_once_each)
{
    InSequence sequence;
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Return(7.0));
    EXPECT_EQ(sut.response(3.0), (response_t{.gain = 5.0, .differential_sensitivity = 7.0}));
}

TEST_F(sensitivity_curve_target_exception_test_t, response_propagates_mean_exception_without_derivative)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.response(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(sensitivity_curve_target_exception_test_t, response_propagates_derivative_exception)
{
    InSequence sequence;
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.response(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

// --------------------------------------------------------------------------------------------------------------------
// sensitivity target admission
// --------------------------------------------------------------------------------------------------------------------

// substitutes values that the real antiderivative promises never to return
struct sensitivity_curve_target_nonfinite_test_t : sensitivity_curve_target_exception_test_t,
                                                   WithParamInterface<nonfinite_value_case_t>
{
    scalar_t const value = GetParam().value;
};

TEST_P(sensitivity_curve_target_nonfinite_test_t, transfer_scalar_rejects_mean)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(value));
    EXPECT_THAT([&] { sut.transfer(3.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::transfer, 3.0));
}

TEST_P(sensitivity_curve_target_nonfinite_test_t, transfer_jet_rejects_mean)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(value));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Return(7.0));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, 2.0}); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::transfer_jet, 3.0));
}

TEST_P(sensitivity_curve_target_nonfinite_test_t, transfer_jet_rejects_derivative)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Return(value));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, 2.0}); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::transfer_jet, 3.0));
}

TEST_P(sensitivity_curve_target_nonfinite_test_t, transfer_jet_rejects_input_tangent_before_evaluation)
{
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, value}); },
        throws_target_error(target_reason_t::input_tangent_not_finite, target_operation_t::transfer_jet, 3.0));
}

// the mock antiderivative also proves that no unassessed mean is evaluated
struct sensitivity_curve_target_first_query_test_t : sensitivity_curve_target_exception_test_t
{
    static constexpr auto first_query = scalar_t{2};
    static constexpr auto before = scalar_t{1.5};

    sensitivity_curve_target_first_query_test_t() { sut.first_query = first_query; }
};

TEST_F(sensitivity_curve_target_first_query_test_t, gain_rejects_coordinate_before_first_query)
{
    EXPECT_THAT([&] { sut.gain(before); },
        throws_target_error(target_reason_t::coordinate_before_first_query, target_operation_t::gain, before));
}

TEST_F(sensitivity_curve_target_first_query_test_t, transfer_scalar_rejects_coordinate_before_first_query)
{
    EXPECT_THAT([&] { sut.transfer(before); },
        throws_target_error(target_reason_t::coordinate_before_first_query, target_operation_t::transfer, before));
}

TEST_F(sensitivity_curve_target_first_query_test_t, transfer_jet_rejects_coordinate_before_first_query)
{
    EXPECT_THAT([&] { sut.transfer(jet_t{before, 1.0}); },
        throws_target_error(target_reason_t::coordinate_before_first_query, target_operation_t::transfer_jet, before));
}

TEST_F(sensitivity_curve_target_first_query_test_t, response_rejects_coordinate_before_first_query)
{
    EXPECT_THAT([&] { sut.response(before); },
        throws_target_error(target_reason_t::coordinate_before_first_query, target_operation_t::gain, before));
}

TEST_F(sensitivity_curve_target_first_query_test_t, response_accepts_origin)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(0.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(0.0)).WillOnce(Return(5.0));
    EXPECT_EQ(sut.response(0.0), (response_t{.gain = 5.0, .differential_sensitivity = 5.0}));
}

TEST_F(sensitivity_curve_target_first_query_test_t, accepts_first_query)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(first_query)).WillOnce(Return(5.0));
    EXPECT_EQ(sut.gain(first_query), 5.0);
}

TEST_F(sensitivity_curve_target_first_query_test_t, accepts_origin)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(0.0)).WillOnce(Return(5.0));
    EXPECT_EQ(sut.gain(0.0), 5.0);
}

INSTANTIATE_TEST_SUITE_P(values, sensitivity_curve_target_nonfinite_test_t, ValuesIn(nonfinite_value_cases),
    test_name_generator_t<nonfinite_value_case_t>{});

TEST_F(sensitivity_curve_target_exception_test_t, transfer_scalar_rejects_overflowing_product)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(4.0)).WillOnce(Return(limits_t::max() / 2.0));
    EXPECT_THAT([&] { sut.transfer(4.0); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::transfer, 4.0));
}

TEST_F(sensitivity_curve_target_exception_test_t, transfer_jet_rejects_overflowing_primal)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(4.0)).WillOnce(Return(limits_t::max() / 2.0));
    EXPECT_CALL(mock_antiderivative, derivative(4.0)).WillOnce(Return(7.0));
    EXPECT_THAT([&] { sut.transfer(jet_t{4.0, 1.0}); },
        throws_target_error(target_reason_t::primal_not_finite, target_operation_t::transfer_jet, 4.0));
}

TEST_F(sensitivity_curve_target_exception_test_t, transfer_jet_rejects_overflowing_tangent)
{
    EXPECT_CALL(mock_antiderivative, mean_integrand(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_antiderivative, derivative(3.0)).WillOnce(Return(limits_t::max() / 2.0));
    EXPECT_THAT([&] { sut.transfer(jet_t{3.0, 4.0}); },
        throws_target_error(target_reason_t::tangent_not_finite, target_operation_t::transfer_jet, 3.0));
}

struct finite_sensitivity_transfer_case_t
{
    char const* name;
    jet_t input;
    scalar_t mean;
    scalar_t derivative;
    jet_t expected;
};

struct sensitivity_curve_target_finite_transfer_test_t : sensitivity_curve_target_exception_test_t,
                                                         WithParamInterface<finite_sensitivity_transfer_case_t>
{};

TEST_P(sensitivity_curve_target_finite_transfer_test_t, scales_mean_and_derivative)
{
    auto const x = primal(GetParam().input);
    EXPECT_CALL(mock_antiderivative, mean_integrand(x)).WillOnce(Return(GetParam().mean));
    EXPECT_CALL(mock_antiderivative, derivative(x)).WillOnce(Return(GetParam().derivative));
    EXPECT_EQ(sut.transfer(GetParam().input), GetParam().expected);
}

finite_sensitivity_transfer_case_t const finite_sensitivity_transfer_cases[] = {
    {"negative_mean", {3.0, 2.0}, -5.0, 7.0, {-15.0, 14.0}},
    {"negative_derivative", {3.0, 2.0}, 5.0, -7.0, {15.0, -14.0}},
    {"negative_input_tangent", {3.0, -2.0}, 5.0, 7.0, {15.0, -14.0}},
    {"zero_input_tangent", {3.0, 0.0}, 5.0, 7.0, {15.0, 0.0}},
    {"origin", {0.0, 2.0}, 5.0, 5.0, {0.0, 10.0}},
    {"largest_finite_values", {2.0, 1.0}, limits_t::max() / 2.0, limits_t::max(), {limits_t::max(), limits_t::max()}},
};
INSTANTIATE_TEST_SUITE_P(values, sensitivity_curve_target_finite_transfer_test_t,
    ValuesIn(finite_sensitivity_transfer_cases), test_name_generator_t<finite_sensitivity_transfer_case_t>{});

static_assert(gain_tolerance_to_integral_tolerance(scalar_t{256}, scalar_t{0x1p-40}) == scalar_t{0x1p-32});

// the extreme finite products are ordinary results
static_assert(gain_tolerance_to_integral_tolerance(scalar_t{1}, limits_t::max()) == limits_t::max());
static_assert(gain_tolerance_to_integral_tolerance(scalar_t{1}, limits_t::denorm_min()) == limits_t::denorm_min());

struct sensitivity_curve_target_builder_test_t : Test
{
    using receipt_t = quadrature::adaptive_integration_receipt_t<scalar_t>;

    struct antiderivative_t
    {
        using scalar_t = crv::float_t;

        constexpr auto mean_integrand(scalar_t) const noexcept -> scalar_t { return scalar_t{2}; }
        constexpr auto derivative(scalar_t) const noexcept -> scalar_t { return scalar_t{3}; }
    };

    struct result_t
    {
        antiderivative_t antiderivative;
        receipt_t receipt;
    };

    struct mock_antiderivative_factory_t
    {
        virtual ~mock_antiderivative_factory_t() = default;
        MOCK_METHOD(result_t, call, (scalar_t domain_end, scalar_t tolerance, int_t depth_limit), (const));
    };
    StrictMock<mock_antiderivative_factory_t> mock_antiderivative_factory;

    struct antiderivative_factory_t
    {
        using scalar_t = crv::float_t;

        template <typename integrand_t>
        using antiderivative_t = sensitivity_curve_target_builder_test_t::antiderivative_t;

        mock_antiderivative_factory_t* mock = nullptr;

        template <typename curve_t>
        auto operator()(curve_t, scalar_t domain_end, scalar_t tolerance, int_t depth_limit) const -> result_t
        {
            return mock->call(domain_end, tolerance, depth_limit);
        }

        template <typename curve_t>
        auto operator()(curve_t, scalar_t domain_end, scalar_t tolerance, auto const&, int_t depth_limit) const
            -> result_t
        {
            return mock->call(domain_end, tolerance, depth_limit);
        }
    };

    using sut_t = sensitivity_curve_target_builder_t<antiderivative_factory_t>;

    static constexpr auto domain_end = scalar_t{64};
    static constexpr auto gain_tolerance = scalar_t{0x1p-30};
    static constexpr auto integral_tolerance = scalar_t{0x1p-24};
    static constexpr auto depth_limit = int_t{37};

    sut_t sut{
        .build_antiderivative = antiderivative_factory_t{&mock_antiderivative_factory},
        .gain_tolerance = gain_tolerance,
        .depth_limit = depth_limit,
    };
};

TEST_F(sensitivity_curve_target_builder_test_t, forwards_integral_tolerance_and_depth_limit)
{
    EXPECT_CALL(mock_antiderivative_factory, call(domain_end, integral_tolerance, depth_limit))
        .WillOnce(Return(result_t{.antiderivative = {},
            .receipt = {.requested_tolerance = integral_tolerance,
                .achieved_error = scalar_t{0x1p-27},
                .max_error = scalar_t{0x1p-28},
                .segment_count = 9,
                .refinement_limited = false}}));

    static_cast<void>(sut(fractional_power_t{.alpha = scalar_t{0.5}}, domain_end));
}

TEST_F(sensitivity_curve_target_builder_test_t, forwards_receipt_diagnostics)
{
    constexpr auto achieved_error = scalar_t{0x1p-27};
    EXPECT_CALL(mock_antiderivative_factory, call(domain_end, integral_tolerance, depth_limit))
        .WillOnce(Return(result_t{.antiderivative = {},
            .receipt = {.requested_tolerance = integral_tolerance,
                .achieved_error = achieved_error,
                .max_error = scalar_t{0x1p-28},
                .segment_count = 9,
                .refinement_limited = false}}));

    auto const result = sut(fractional_power_t{.alpha = scalar_t{0.5}}, domain_end);

    EXPECT_EQ(result.achieved_error, achieved_error);
}

struct monotone_sensitivity_curve_target_builder_test_t : Test
{
    using antiderivative_t = sensitivity_curve_target_builder_test_t::antiderivative_t;
    using result_t = sensitivity_curve_target_builder_test_t::result_t;

    static constexpr auto curve = fractional_power_t{.alpha = scalar_t{0.5}};
    static constexpr auto domain_end = scalar_t{64};
    static constexpr auto gain_tolerance = scalar_t{0x1p-30};
    static constexpr auto integral_tolerance = scalar_t{0x1p-24};
    static constexpr auto first_query = scalar_t{0x1p-10};
    static constexpr auto depth_limit = int_t{37};
    using critical_points_t = std::array<scalar_t, 2>;
    static constexpr auto critical_points = critical_points_t{3.0, 7.0};

    struct mock_antiderivative_factory_t
    {
        virtual ~mock_antiderivative_factory_t() = default;
        MOCK_METHOD(result_t, call,
            (fractional_power_t, scalar_t, scalar_t, scalar_t, scalar_t, std::vector<scalar_t>, int_t), (const));
    };
    StrictMock<mock_antiderivative_factory_t> mock_antiderivative_factory;

    struct antiderivative_factory_t
    {
        using scalar_t = crv::float_t;

        template <typename integrand_t>
        using antiderivative_t = monotone_sensitivity_curve_target_builder_test_t::antiderivative_t;

        mock_antiderivative_factory_t* mock;

        auto operator()(fractional_power_t curve, scalar_t domain_end, scalar_t tolerance, scalar_t mean_tolerance,
            scalar_t first_query, auto const& points, int_t depth_limit) const -> result_t
        {
            return mock->call(curve, domain_end, tolerance, mean_tolerance, first_query,
                std::vector<scalar_t>{std::ranges::begin(points), std::ranges::end(points)}, depth_limit);
        }
    };

    using sut_t = monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    static_assert(std::same_as<sut_t::target_t<fractional_power_t>,
        sensitivity_curve_target_builder_test_t::sut_t::target_t<fractional_power_t>>);

    sut_t sut{
        .build_antiderivative = antiderivative_factory_t{&mock_antiderivative_factory},
        .gain_tolerance = gain_tolerance,
        .first_query = first_query,
        .depth_limit = depth_limit,
    };
};

TEST_F(monotone_sensitivity_curve_target_builder_test_t, forwards_tolerances_and_first_query_without_critical_points)
{
    EXPECT_CALL(mock_antiderivative_factory,
        call(Field(&fractional_power_t::alpha, curve.alpha), domain_end, integral_tolerance, gain_tolerance,
            first_query, IsEmpty(), depth_limit))
        .WillOnce(Return(result_t{}));

    static_cast<void>(sut(curve, domain_end));
}

TEST_F(monotone_sensitivity_curve_target_builder_test_t, forwards_critical_points_tolerances_and_first_query)
{
    EXPECT_CALL(mock_antiderivative_factory,
        call(Field(&fractional_power_t::alpha, curve.alpha), domain_end, integral_tolerance, gain_tolerance,
            first_query, ElementsAreArray(critical_points), depth_limit))
        .WillOnce(Return(result_t{}));

    static_cast<void>(sut(curve, domain_end, critical_points));
}

TEST_F(monotone_sensitivity_curve_target_builder_test_t, forwards_limited_receipt)
{
    auto const receipt = sensitivity_curve_target_builder_test_t::receipt_t{
        .requested_tolerance = integral_tolerance,
        .achieved_error = gain_tolerance * 2.0,
        .max_error = gain_tolerance,
        .segment_count = 9,
        .refinement_limited = true,
        .limited_mean_error = quadrature::mean_error_t<scalar_t>{.error = gain_tolerance * 3.0, .coordinate = 5.0},
    };
    EXPECT_CALL(mock_antiderivative_factory,
        call(_, domain_end, integral_tolerance, gain_tolerance, first_query, _, depth_limit))
        .WillOnce(Return(result_t{.antiderivative = {}, .receipt = receipt}));

    auto const result = sut(curve, domain_end);

    EXPECT_EQ(result.achieved_error, receipt.achieved_error);
    EXPECT_EQ(result.max_error, receipt.max_error);
    EXPECT_EQ(result.refinement_limited, receipt.refinement_limited);
    EXPECT_EQ(result.limited_gain_error, receipt.limited_mean_error);
    EXPECT_EQ(result.target.gain(1.0), 2.0);
}

TEST_F(monotone_sensitivity_curve_target_builder_test_t, target_rejects_coordinates_before_first_query)
{
    EXPECT_CALL(mock_antiderivative_factory, call(_, _, _, _, _, _, _)).WillOnce(Return(result_t{}));

    EXPECT_EQ(sut(curve, domain_end).target.first_query, first_query);
}

TEST_F(monotone_sensitivity_curve_target_builder_test_t, rejects_invalid_gain_tolerance_before_construction)
{
    sut.gain_tolerance = 0.0;
    using error_t = gain_tolerance_error_t<scalar_t>;

    EXPECT_THAT([&] { static_cast<void>(sut(curve, domain_end, critical_points)); },
        throws_diagnostic<error_t>(
            Field(&error_t::reason, gain_tolerance_error_reason_t::gain_tolerance_not_positive)));
}

// --------------------------------------------------------------------------------------------------------------------
// admission
// --------------------------------------------------------------------------------------------------------------------

// runs one case through both overloads; the strict factory proves that construction never starts
struct sensitivity_curve_target_builder_admission_test_t : sensitivity_curve_target_builder_test_t
{
    static constexpr auto curve = fractional_power_t{.alpha = scalar_t{0.5}};

    auto build(scalar_t end) const -> void { static_cast<void>(sut(curve, end)); }
    auto build_with_critical_points(scalar_t end) const -> void { static_cast<void>(sut(curve, end, std::array{1.0})); }
};

struct invalid_domain_end_case_t
{
    char const* name;
    scalar_t domain_end;
    scalar_t gain_tolerance;
    quadrature::partition_error_reason_t reason;
};

struct sensitivity_curve_target_builder_invalid_domain_end_test_t : sensitivity_curve_target_builder_admission_test_t,
                                                                    WithParamInterface<invalid_domain_end_case_t>
{
    using error_t = quadrature::partition_error_t<scalar_t>;

    static auto throws_expected()
    {
        return throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, GetParam().reason), Field(&error_t::index, 0),
            Field(&error_t::coordinate, NanSensitiveDoubleEq(GetParam().domain_end))));
    }

    auto SetUp() -> void override { sut.gain_tolerance = GetParam().gain_tolerance; }
};

TEST_P(sensitivity_curve_target_builder_invalid_domain_end_test_t, reports_partition_error)
{
    EXPECT_THAT([&] { build(GetParam().domain_end); }, throws_expected());
}

TEST_P(sensitivity_curve_target_builder_invalid_domain_end_test_t, reports_partition_error_with_critical_points)
{
    EXPECT_THAT([&] { build_with_critical_points(GetParam().domain_end); }, throws_expected());
}

invalid_domain_end_case_t const invalid_domain_end_cases[] = {
    {"nan", limits_t::quiet_NaN(), 1e-10, quadrature::partition_error_reason_t::domain_end_not_finite},
    {"positive_infinity", limits_t::infinity(), 1e-10, quadrature::partition_error_reason_t::domain_end_not_finite},
    {"negative_infinity", -limits_t::infinity(), 1e-10, quadrature::partition_error_reason_t::domain_end_not_finite},
    {"zero", 0.0, 1e-10, quadrature::partition_error_reason_t::domain_end_not_positive},
    {"negative", -1.0, 1e-10, quadrature::partition_error_reason_t::domain_end_not_positive},
    {"before_gain_tolerance", -1.0, limits_t::quiet_NaN(),
        quadrature::partition_error_reason_t::domain_end_not_positive},
};
INSTANTIATE_TEST_SUITE_P(domain_ends, sensitivity_curve_target_builder_invalid_domain_end_test_t,
    ValuesIn(invalid_domain_end_cases), test_name_generator_t<invalid_domain_end_case_t>{});

struct invalid_gain_tolerance_case_t
{
    char const* name;
    scalar_t domain_end;
    scalar_t gain_tolerance;
    gain_tolerance_error_reason_t reason;
};

struct sensitivity_curve_target_builder_invalid_gain_tolerance_test_t
    : sensitivity_curve_target_builder_admission_test_t,
      WithParamInterface<invalid_gain_tolerance_case_t>
{
    using error_t = gain_tolerance_error_t<scalar_t>;

    static auto throws_expected()
    {
        return throws_diagnostic<error_t>(
            AllOf(Field(&error_t::reason, GetParam().reason), Field(&error_t::domain_end, GetParam().domain_end),
                Field(&error_t::gain_tolerance, NanSensitiveDoubleEq(GetParam().gain_tolerance))));
    }

    auto SetUp() -> void override { sut.gain_tolerance = GetParam().gain_tolerance; }
};

TEST_P(sensitivity_curve_target_builder_invalid_gain_tolerance_test_t, reports_reason_and_factors)
{
    EXPECT_THAT([&] { build(GetParam().domain_end); }, throws_expected());
}

TEST_P(sensitivity_curve_target_builder_invalid_gain_tolerance_test_t, reports_reason_and_factors_with_critical_points)
{
    EXPECT_THAT([&] { build_with_critical_points(GetParam().domain_end); }, throws_expected());
}

invalid_gain_tolerance_case_t const invalid_gain_tolerance_cases[] = {
    {"nan", 64.0, limits_t::quiet_NaN(), gain_tolerance_error_reason_t::gain_tolerance_not_finite},
    {"positive_infinity", 64.0, limits_t::infinity(), gain_tolerance_error_reason_t::gain_tolerance_not_finite},
    {"negative_infinity", 64.0, -limits_t::infinity(), gain_tolerance_error_reason_t::gain_tolerance_not_finite},
    {"zero", 64.0, 0.0, gain_tolerance_error_reason_t::gain_tolerance_not_positive},
    {"negative", 64.0, -1e-10, gain_tolerance_error_reason_t::gain_tolerance_not_positive},
    {"overflowing_product", 64.0, limits_t::max(), gain_tolerance_error_reason_t::integral_tolerance_not_finite},
    {"underflowing_product", 0.25, limits_t::denorm_min(),
        gain_tolerance_error_reason_t::integral_tolerance_rounds_to_zero},
};
INSTANTIATE_TEST_SUITE_P(gain_tolerances, sensitivity_curve_target_builder_invalid_gain_tolerance_test_t,
    ValuesIn(invalid_gain_tolerance_cases), test_name_generator_t<invalid_gain_tolerance_case_t>{});

TEST(curve_target_sensitivity_test, builder_scales_gain_tolerance_into_integral_units)
{
    auto constexpr domain_end = scalar_t{64};
    auto constexpr gain_tolerance = scalar_t{0x1p-30};
    auto constexpr expected_integral_tolerance = scalar_t{0x1p-24};

    EXPECT_DOUBLE_EQ(expected_integral_tolerance, gain_tolerance_to_integral_tolerance(domain_end, gain_tolerance));
}

} // namespace
} // namespace crv::target
