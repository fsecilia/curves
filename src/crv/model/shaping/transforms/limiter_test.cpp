// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "limiter.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <exception>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <string_view>

namespace crv::shaping::transforms {
namespace {

struct shaping_transforms_limiter_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    struct mock_transition_t
    {
        virtual ~mock_transition_t() = default;

        MOCK_METHOD(scalar_t, value, (scalar_t), (const));
        MOCK_METHOD(scalar_t, derivative, (scalar_t), (const));
        MOCK_METHOD(scalar_t, antiderivative, (scalar_t), (const));
    };
    StrictMock<mock_transition_t> mock_transition;

    struct transition_t
    {
        mock_transition_t* mock;

        auto value(scalar_t u) const -> scalar_t { return mock->value(u); }
        auto derivative(scalar_t u) const -> scalar_t { return mock->derivative(u); }
        auto antiderivative(scalar_t u) const -> scalar_t { return mock->antiderivative(u); }

        auto value(jet_t u) const -> jet_t
        {
            auto const value = primal(u);
            return {this->value(value), derivative(value) * tangent(u)};
        }

        auto antiderivative(jet_t u) const -> jet_t
        {
            auto const value = primal(u);
            return {antiderivative(value), this->value(value) * tangent(u)};
        }
    };

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;

        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        mock_curve_t* mock;

        auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
    };

    using upper_t = upper_limiter_t<scalar_t, transition_t>;
    using lower_t = lower_limiter_t<scalar_t, transition_t>;

    static constexpr auto bound = scalar_t{2};
    static constexpr auto delta_y = scalar_t{0.5};
    static constexpr auto half_integral = scalar_t{0.25};
    static constexpr auto tolerance = scalar_t{1e-12};
    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();

    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;
    static constexpr auto nested_failure = diagnostic_t{
        .reason = curve_evaluation_error_t::nan,
        .operation = curve_evaluation_operation_t::evaluation,
        .coordinate = 5.0,
    };

    static auto limiter_failure(curve_evaluation_error_t reason) -> diagnostic_t
    {
        return {.reason = reason, .operation = curve_evaluation_operation_t::limiter, .coordinate = 3.0};
    }

    static auto upper_half_width(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        return -std::log1p(-requested_delta_y / requested_bound) / (scalar_t{2} * j_half);
    }

    static auto lower_half_width(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        auto const ratio = requested_delta_y / requested_bound;
        auto const log_ratio_plus_one = std::isfinite(ratio)
            ? std::log1p(ratio)
            : std::log(requested_delta_y) - std::log(requested_bound) + std::log1p(requested_bound / requested_delta_y);
        return log_ratio_plus_one / (scalar_t{2} * j_half);
    }

    static auto upper_lower_log(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        return std::log(requested_bound) - upper_half_width(requested_bound, requested_delta_y, j_half);
    }

    static auto upper_upper_log(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        return std::log(requested_bound) + upper_half_width(requested_bound, requested_delta_y, j_half);
    }

    static auto lower_lower_log(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        return std::log(requested_bound) - lower_half_width(requested_bound, requested_delta_y, j_half);
    }

    static auto lower_upper_log(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> scalar_t
    {
        return std::log(requested_bound) + lower_half_width(requested_bound, requested_delta_y, j_half);
    }

    auto construct_upper(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> upper_t
    {
        EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(j_half));
        return upper_t::construct(requested_bound, requested_delta_y, transition_t{&mock_transition}).value();
    }

    auto construct_lower(scalar_t requested_bound = bound, scalar_t requested_delta_y = delta_y,
        scalar_t j_half = half_integral) -> lower_t
    {
        EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(j_half));
        return lower_t::construct(requested_bound, requested_delta_y, transition_t{&mock_transition}).value();
    }
};

TEST_F(shaping_transforms_limiter_test_t, upper_nominal_bound_deflects_down_by_delta_y)
{
    EXPECT_CALL(mock_transition, antiderivative(_)).Times(2).WillRepeatedly(Return(half_integral));
    auto const sut = upper_t::construct(bound, delta_y, transition_t{&mock_transition}).value();
    EXPECT_NEAR(sut(bound), bound - delta_y, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, lower_nominal_bound_deflects_up_by_delta_y)
{
    EXPECT_CALL(mock_transition, antiderivative(_)).Times(2).WillRepeatedly(Return(half_integral));
    auto const sut = lower_t::construct(bound, delta_y, transition_t{&mock_transition}).value();
    EXPECT_NEAR(sut(bound), bound + delta_y, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, upper_is_exact_identity_below_support)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_lower_log() - scalar_t{1});
    EXPECT_EQ(sut(output), output);
}

TEST_F(shaping_transforms_limiter_test_t, upper_is_exact_plateau_above_support)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_upper_log() + scalar_t{1});
    EXPECT_EQ(sut(output), bound);
}

TEST_F(shaping_transforms_limiter_test_t, lower_is_exact_plateau_below_support)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_lower_log() - scalar_t{1});
    EXPECT_EQ(sut(output), bound);
}

TEST_F(shaping_transforms_limiter_test_t, lower_is_exact_identity_above_support)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_upper_log() + scalar_t{1});
    EXPECT_EQ(sut(output), output);
}

TEST_F(shaping_transforms_limiter_test_t, upper_lower_support_boundary_is_exact_identity)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_lower_log());
    EXPECT_EQ(sut(output), output);
}

TEST_F(shaping_transforms_limiter_test_t, upper_upper_support_boundary_is_exact_plateau)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_upper_log());
    EXPECT_EQ(sut(output), bound);
}

TEST_F(shaping_transforms_limiter_test_t, lower_lower_support_boundary_is_exact_plateau)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_lower_log());
    EXPECT_EQ(sut(output), bound);
}

TEST_F(shaping_transforms_limiter_test_t, lower_upper_support_boundary_is_exact_identity)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_upper_log());
    EXPECT_EQ(sut(output), output);
}

TEST_F(shaping_transforms_limiter_test_t, upper_transition_uses_antiderivative_formula)
{
    auto const u = scalar_t{0.25};
    auto const j = scalar_t{0.04};
    auto const half_width = upper_half_width();
    auto const output = std::exp(upper_upper_log() - scalar_t{2} * half_width * u);
    auto const sut = construct_upper();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(u, tolerance))).WillOnce(Return(j));
    auto const expected = bound * std::exp(-scalar_t{2} * half_width * j);
    EXPECT_NEAR(sut(output), expected, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, lower_transition_uses_antiderivative_formula)
{
    auto const u = scalar_t{0.25};
    auto const j = scalar_t{0.04};
    auto const half_width = lower_half_width();
    auto const output = std::exp(lower_lower_log() + scalar_t{2} * half_width * u);
    auto const sut = construct_lower();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(u, tolerance))).WillOnce(Return(j));
    auto const expected = bound * std::exp(scalar_t{2} * half_width * j);
    EXPECT_NEAR(sut(output), expected, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, applied_upper_is_exact_identity_at_lower_support)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_lower_log());
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), output);
}

TEST_F(shaping_transforms_limiter_test_t, applied_upper_transition_uses_antiderivative_formula)
{
    auto const u = scalar_t{0.25};
    auto const j = scalar_t{0.04};
    auto const half_width = upper_half_width();
    auto const output = std::exp(upper_upper_log() - scalar_t{2} * half_width * u);
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(u, tolerance))).WillOnce(Return(j));
    auto const expected = bound * std::exp(-scalar_t{2} * half_width * j);
    EXPECT_NEAR(sut.apply(curve_t{&mock_curve}, 3.0), expected, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, applied_upper_is_exact_plateau_at_upper_support)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_upper_log());
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), bound);
}

TEST_F(shaping_transforms_limiter_test_t, applied_upper_absorbs_positive_overflow)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(inf_value));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), bound);
}

TEST_F(shaping_transforms_limiter_test_t, applied_lower_is_exact_plateau_at_lower_support)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_lower_log());
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), bound);
}

TEST_F(shaping_transforms_limiter_test_t, applied_lower_transition_uses_antiderivative_formula)
{
    auto const u = scalar_t{0.25};
    auto const j = scalar_t{0.04};
    auto const half_width = lower_half_width();
    auto const output = std::exp(lower_lower_log() + scalar_t{2} * half_width * u);
    auto const sut = construct_lower();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(u, tolerance))).WillOnce(Return(j));
    auto const expected = bound * std::exp(scalar_t{2} * half_width * j);
    EXPECT_NEAR(sut.apply(curve_t{&mock_curve}, 3.0), expected, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, applied_lower_is_exact_identity_at_upper_support)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_upper_log());
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(output));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), output);
}

TEST_F(shaping_transforms_limiter_test_t, applied_lower_preserves_positive_overflow)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(inf_value));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), inf_value);
}

TEST_F(shaping_transforms_limiter_test_t, applied_zero_lower_preserves_positive_overflow)
{
    auto const sut = lower_t::construct(0.0, 0.0, transition_t{&mock_transition}).value();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(inf_value));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, 3.0), inf_value);
}

TEST_F(shaping_transforms_limiter_test_t, upper_preserves_nested_evaluation_diagnostic)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(throw_diagnostic_t{nested_failure});
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        throws_diagnostic<diagnostic_t>(nested_failure));
}

TEST_F(shaping_transforms_limiter_test_t, lower_preserves_nested_evaluation_diagnostic)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(throw_diagnostic_t{nested_failure});
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        throws_diagnostic<diagnostic_t>(nested_failure));
}

TEST_F(shaping_transforms_limiter_test_t, upper_jet_absorbs_positive_overflow_without_curve_jet)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(inf_value));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 7.0}), (jet_t{bound, 0.0}));
}

// the scalar overflow selects the identity side, and the curve then reports that it has no finite jet
TEST_F(shaping_transforms_limiter_test_t, lower_jet_preserves_curve_rejection_after_positive_overflow)
{
    auto const sut = construct_lower();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(inf_value));
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 7.0})).WillOnce(throw_diagnostic_t{nested_failure});
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 7.0})); },
        throws_diagnostic<diagnostic_t>(nested_failure));
}

TEST_F(shaping_transforms_limiter_test_t, failure_describes_itself_through_standard_base)
{
    auto const sut = construct_lower();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(nan_value));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        ThrowsMessage<std::exception>("curve limiter failed: nan at input 3"));
}

struct transition_failure_case_t
{
    char const* name;
    float_t integral;
    curve_evaluation_error_t reason;
};

transition_failure_case_t const transition_failure_cases[] = {
    {"nan", std::numeric_limits<float_t>::quiet_NaN(), curve_evaluation_error_t::nan},
    {"overflow", 1000.0, curve_evaluation_error_t::unexpected_positive_infinity},
};

struct shaping_transforms_limiter_transition_failure_test_t : shaping_transforms_limiter_test_t,
                                                              WithParamInterface<transition_failure_case_t>
{
    lower_t const sut = construct_lower();
};

TEST_P(shaping_transforms_limiter_transition_failure_test_t, scalar_reports_transition_arithmetic)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(GetParam().integral));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        throws_diagnostic<diagnostic_t>(limiter_failure(GetParam().reason)));
}

TEST_P(shaping_transforms_limiter_transition_failure_test_t, jet_reports_primal_before_tangent)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 7.0})).WillOnce(Return(jet_t{bound, 11.0}));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(GetParam().integral));
    EXPECT_CALL(mock_transition, value(DoubleNear(0.5, tolerance))).WillOnce(Return(nan_value));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 7.0})); },
        throws_diagnostic<diagnostic_t>(limiter_failure(GetParam().reason)));
}

INSTANTIATE_TEST_SUITE_P(integrals, shaping_transforms_limiter_transition_failure_test_t,
    ValuesIn(transition_failure_cases), test_name_generator_t<transition_failure_case_t>{});

struct shaping_transforms_limiter_tangent_failure_test_t : shaping_transforms_limiter_test_t,
                                                           WithParamInterface<float_t>
{};

TEST_P(shaping_transforms_limiter_tangent_failure_test_t, finite_primal_reports_nonfinite_derivative)
{
    auto const sut = construct_upper();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 7.0})).WillOnce(Return(jet_t{bound, 11.0}));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(half_integral));
    EXPECT_CALL(mock_transition, value(DoubleNear(0.5, tolerance))).WillOnce(Return(GetParam()));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 7.0})); },
        throws_diagnostic<diagnostic_t>(limiter_failure(curve_evaluation_error_t::nonfinite_derivative)));
}

INSTANTIATE_TEST_SUITE_P(transition_values, shaping_transforms_limiter_tangent_failure_test_t,
    Values(std::numeric_limits<float_t>::infinity(), -std::numeric_limits<float_t>::infinity(),
        std::numeric_limits<float_t>::quiet_NaN()));

TEST_F(shaping_transforms_limiter_test_t, transition_jet_uses_analytic_derivative_multiplier)
{
    auto const u = scalar_t{0.25};
    auto const j = scalar_t{0.04};
    auto const h = scalar_t{0.3};
    auto const input_tangent = scalar_t{1.7};
    auto const half_width = upper_half_width();
    auto const output = std::exp(upper_upper_log() - scalar_t{2} * half_width * u);
    auto const sut = construct_upper();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(u, tolerance))).WillOnce(Return(j));
    EXPECT_CALL(mock_transition, value(DoubleNear(u, tolerance))).WillOnce(Return(h));
    auto const limited = bound * std::exp(-scalar_t{2} * half_width * j);
    auto const expected = input_tangent * limited / output * h;
    EXPECT_NEAR(sut(jet_t{output, input_tangent}).df, expected, tolerance);
}

TEST_F(shaping_transforms_limiter_test_t, plateau_jet_has_exact_zero_tangent)
{
    auto const sut = construct_lower();
    auto const output = std::exp(lower_lower_log() - scalar_t{1});
    EXPECT_EQ(sut(jet_t{output, scalar_t{9}}), (jet_t{bound, scalar_t{0}}));
}

TEST_F(shaping_transforms_limiter_test_t, identity_jet_is_exactly_preserved)
{
    auto const sut = construct_upper();
    auto const output = std::exp(upper_lower_log() - scalar_t{1});
    auto const input = jet_t{output, scalar_t{9}};
    EXPECT_EQ(sut(input), input);
}

TEST_F(shaping_transforms_limiter_test_t, positive_lower_plateau_skips_curve_jet)
{
    auto const limiter = construct_lower();
    auto const curve_value = std::exp(lower_lower_log() - scalar_t{1});
    auto const input = jet_t{scalar_t{3}, scalar_t{7}};
    EXPECT_CALL(mock_curve, scalar(primal(input))).WillOnce(Return(curve_value));
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, input), (jet_t{bound, scalar_t{0}}));
}

TEST_F(shaping_transforms_limiter_test_t, non_plateau_jet_probes_scalar_then_evaluates_curve_jet)
{
    auto const limiter = construct_lower();
    auto const curve_value = std::exp(lower_upper_log() + scalar_t{1});
    auto const input = jet_t{scalar_t{3}, scalar_t{7}};
    auto const curve_jet = jet_t{curve_value, scalar_t{11}};
    EXPECT_CALL(mock_curve, scalar(primal(input))).WillOnce(Return(curve_value));
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(curve_jet));
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, input), curve_jet);
}

TEST_F(shaping_transforms_limiter_test_t, zero_upper_scalar_skips_curve_completely)
{
    auto const limiter = upper_t::construct(scalar_t{0}, scalar_t{0}, transition_t{&mock_transition}).value();
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, scalar_t{3}), scalar_t{0});
}

TEST_F(shaping_transforms_limiter_test_t, zero_upper_jet_skips_curve_completely)
{
    auto const limiter = upper_t::construct(scalar_t{0}, scalar_t{0}, transition_t{&mock_transition}).value();
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, jet_t{scalar_t{3}, scalar_t{7}}), (jet_t{scalar_t{0}, scalar_t{0}}));
}

TEST_F(shaping_transforms_limiter_test_t, zero_lower_scalar_is_direct_curve_identity)
{
    auto const limiter = lower_t::construct(scalar_t{0}, scalar_t{0}, transition_t{&mock_transition}).value();
    EXPECT_CALL(mock_curve, scalar(scalar_t{3})).WillOnce(Return(scalar_t{5}));
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, scalar_t{3}), scalar_t{5});
}

TEST_F(shaping_transforms_limiter_test_t, zero_lower_jet_is_direct_curve_identity)
{
    auto const limiter = lower_t::construct(scalar_t{0}, scalar_t{0}, transition_t{&mock_transition}).value();
    auto const input = jet_t{scalar_t{3}, scalar_t{7}};
    auto const curve_jet = jet_t{scalar_t{5}, scalar_t{11}};
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(curve_jet));
    EXPECT_EQ(limiter.apply(curve_t{&mock_curve}, input), curve_jet);
}

struct shaping_transforms_limiter_transition_endpoint_value_test_t : shaping_transforms_limiter_test_t,
                                                                     WithParamInterface<float_t>
{};

TEST_P(shaping_transforms_limiter_transition_endpoint_value_test_t,
    floating_transition_endpoint_value_inside_support_does_not_change_plateau_control_flow)
{
    auto const transition_value = GetParam();
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).Times(2).WillRepeatedly(Return(half_integral));
    auto const limiter = lower_t::construct(bound, delta_y, transition_t{&mock_transition}).value();
    auto const input = jet_t{scalar_t{3}, scalar_t{7}};
    auto const curve_jet = jet_t{bound, scalar_t{11}};
    EXPECT_CALL(mock_curve, scalar(primal(input))).WillOnce(Return(bound));
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(curve_jet));
    EXPECT_CALL(mock_transition, value(scalar_t{0.5})).WillOnce(Return(transition_value));
    auto const expected = curve_jet.df * (bound + delta_y) / bound * transition_value;
    EXPECT_NEAR(limiter.apply(curve_t{&mock_curve}, input).df, expected, tolerance);
}

INSTANTIATE_TEST_SUITE_P(shaping_transforms_limiter_transition_endpoint_values,
    shaping_transforms_limiter_transition_endpoint_value_test_t, Values(float_t{0}, float_t{1}));

struct invalid_limiter_input_t
{
    std::string_view name;
    bool upper;
    float_t bound;
    float_t delta_y;
    limiter_error_t error;
};

struct shaping_transforms_limiter_invalid_input_test_t : shaping_transforms_limiter_test_t,
                                                         WithParamInterface<invalid_limiter_input_t>
{};

TEST_P(shaping_transforms_limiter_invalid_input_test_t, rejects_invalid_input)
{
    auto const& param = GetParam();
    if (param.upper)
    {
        auto const result = upper_t::construct(param.bound, param.delta_y, transition_t{&mock_transition});
        EXPECT_EQ(result, std::unexpected{param.error});
    }
    else
    {
        auto const result = lower_t::construct(param.bound, param.delta_y, transition_t{&mock_transition});
        EXPECT_EQ(result, std::unexpected{param.error});
    }
}

INSTANTIATE_TEST_SUITE_P(shaping_transforms_limiter_invalid_inputs, shaping_transforms_limiter_invalid_input_test_t,
    Values(invalid_limiter_input_t{"upper_nan_bound", true, std::numeric_limits<float_t>::quiet_NaN(), 0.1,
               limiter_error_t::bound_not_finite},
        invalid_limiter_input_t{"lower_infinite_bound", false, std::numeric_limits<float_t>::infinity(), 0.1,
            limiter_error_t::bound_not_finite},
        invalid_limiter_input_t{"upper_negative_bound", true, -1.0, 0.1, limiter_error_t::bound_negative},
        invalid_limiter_input_t{"lower_nan_delta", false, 1.0, std::numeric_limits<float_t>::quiet_NaN(),
            limiter_error_t::delta_y_not_finite},
        invalid_limiter_input_t{"upper_infinite_delta", true, 1.0, std::numeric_limits<float_t>::infinity(),
            limiter_error_t::delta_y_not_finite},
        invalid_limiter_input_t{"lower_negative_delta", false, 1.0, -0.1, limiter_error_t::delta_y_negative},
        invalid_limiter_input_t{
            "upper_zero_bound_soft", true, 0.0, 0.1, limiter_error_t::zero_bound_requires_zero_delta_y},
        invalid_limiter_input_t{
            "lower_zero_bound_soft", false, 0.0, 0.1, limiter_error_t::zero_bound_requires_zero_delta_y},
        invalid_limiter_input_t{
            "upper_positive_bound_hard", true, 1.0, 0.0, limiter_error_t::positive_bound_requires_positive_delta_y},
        invalid_limiter_input_t{
            "lower_positive_bound_hard", false, 1.0, 0.0, limiter_error_t::positive_bound_requires_positive_delta_y},
        invalid_limiter_input_t{
            "upper_delta_equals_bound", true, 1.0, 1.0, limiter_error_t::upper_delta_y_not_below_bound},
        invalid_limiter_input_t{
            "upper_delta_exceeds_bound", true, 1.0, 2.0, limiter_error_t::upper_delta_y_not_below_bound}),
    test_name_generator_t<invalid_limiter_input_t>{});

struct invalid_half_integral_t
{
    std::string_view name;
    float_t value;
    limiter_error_t error;
};

struct shaping_transforms_limiter_invalid_transition_test_t : shaping_transforms_limiter_test_t,
                                                              WithParamInterface<invalid_half_integral_t>
{};

TEST_P(shaping_transforms_limiter_invalid_transition_test_t, rejects_invalid_half_integral)
{
    auto const& param = GetParam();
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(param.value));
    auto const result = upper_t::construct(bound, delta_y, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{param.error});
}

INSTANTIATE_TEST_SUITE_P(shaping_transforms_limiter_invalid_transition_half_integrals,
    shaping_transforms_limiter_invalid_transition_test_t,
    Values(invalid_half_integral_t{"nan", std::numeric_limits<float_t>::quiet_NaN(),
               limiter_error_t::transition_half_integral_not_finite},
        invalid_half_integral_t{
            "infinity", std::numeric_limits<float_t>::infinity(), limiter_error_t::transition_half_integral_not_finite},
        invalid_half_integral_t{"zero", 0.0, limiter_error_t::transition_half_integral_not_positive},
        invalid_half_integral_t{"negative", -0.1, limiter_error_t::transition_half_integral_not_positive}),
    test_name_generator_t<invalid_half_integral_t>{});

TEST_F(shaping_transforms_limiter_test_t, rejects_upper_support_with_overflowing_exponential)
{
    auto const edge_bound = std::numeric_limits<scalar_t>::max() / scalar_t{2};
    auto const edge_delta = edge_bound / scalar_t{2};
    auto const upper_log = upper_upper_log(edge_bound, edge_delta);
    ASSERT_TRUE(std::isfinite(upper_log));
    ASSERT_GT(upper_log, std::log(std::numeric_limits<scalar_t>::max()));
    ASSERT_TRUE(std::isinf(std::exp(upper_log)));

    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(half_integral));
    auto const result = upper_t::construct(edge_bound, edge_delta, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::upper_support_not_representable});
}

TEST_F(shaping_transforms_limiter_test_t, rejects_upper_support_at_rounded_log_maximum)
{
    auto const edge_bound = std::numeric_limits<scalar_t>::max();
    auto const edge_delta = edge_bound * std::numeric_limits<scalar_t>::epsilon();
    ASSERT_GT(upper_half_width(edge_bound, edge_delta), scalar_t{0});
    ASSERT_EQ(upper_upper_log(edge_bound, edge_delta), std::log(edge_bound));

    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(half_integral));
    auto const result = upper_t::construct(edge_bound, edge_delta, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::upper_support_not_representable});
}

TEST_F(shaping_transforms_limiter_test_t, accepts_upper_support_immediately_below_rounded_log_maximum)
{
    auto const edge_bound = scalar_t{1};
    auto const edge_delta = scalar_t{0.5};
    auto const log_max = std::log(std::numeric_limits<scalar_t>::max());
    auto const target_log = std::nextafter(log_max, scalar_t{0});
    auto const j_half = -std::log1p(-edge_delta / edge_bound) / (scalar_t{2} * target_log);
    auto const upper_log = upper_upper_log(edge_bound, edge_delta, j_half);
    ASSERT_EQ(upper_log, target_log);
    auto const upper = std::exp(upper_log);
    ASSERT_TRUE(std::isfinite(upper));

    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(j_half));
    auto const result = upper_t::construct(edge_bound, edge_delta, transition_t{&mock_transition});
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ((*result)(upper), edge_bound);
}

TEST_F(shaping_transforms_limiter_test_t, rejects_lower_support_above_representable_range)
{
    auto const max = std::numeric_limits<scalar_t>::max();
    auto const result = lower_t::construct(max * scalar_t{0.75}, max * scalar_t{0.5}, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::lower_support_not_representable});
}

TEST_F(shaping_transforms_limiter_test_t, accepts_lower_transition_ending_at_maximum_output)
{
    auto const bound_at_edge = std::numeric_limits<scalar_t>::max() / scalar_t{4};
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(scalar_t{0.25}));
    auto const result = lower_t::construct(bound_at_edge, bound_at_edge, transition_t{&mock_transition});
    EXPECT_TRUE(result.has_value());
}

TEST_F(shaping_transforms_limiter_test_t, rejects_lower_transition_ending_immediately_above_maximum_output)
{
    auto const bound_at_edge = std::numeric_limits<scalar_t>::max() / scalar_t{4};
    auto const delta_above_edge = std::nextafter(bound_at_edge, std::numeric_limits<scalar_t>::infinity());
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(scalar_t{0.25}));
    auto const result = lower_t::construct(bound_at_edge, delta_above_edge, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::lower_support_not_representable});
}

TEST_F(shaping_transforms_limiter_test_t, accepts_logarithmic_half_width_when_delta_over_bound_overflows)
{
    auto const tiny_bound = std::numeric_limits<scalar_t>::denorm_min();
    auto const large_delta = scalar_t{1e-15};
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(scalar_t{1}));
    auto const result = lower_t::construct(tiny_bound, large_delta, transition_t{&mock_transition});
    EXPECT_TRUE(result.has_value());
}

TEST_F(shaping_transforms_limiter_test_t, lower_transition_uses_logarithmic_evaluation_when_exp_overflows)
{
    auto const tiny_bound = std::numeric_limits<scalar_t>::denorm_min();
    auto const large_delta = scalar_t{1e-15};
    auto const j_half = scalar_t{0.5};
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).Times(2).WillRepeatedly(Return(j_half));
    auto const sut = lower_t::construct(tiny_bound, large_delta, transition_t{&mock_transition}).value();
    EXPECT_NEAR(sut(tiny_bound), tiny_bound + large_delta, large_delta * scalar_t{1e-12});
}

TEST_F(shaping_transforms_limiter_test_t, rejects_nonfinite_derived_half_width)
{
    auto const tiny = std::numeric_limits<scalar_t>::denorm_min();
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(tiny));
    auto const result = upper_t::construct(bound, delta_y, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::log_half_width_not_finite});
}

TEST_F(shaping_transforms_limiter_test_t, rejects_positive_softness_that_rounds_to_zero_half_width)
{
    auto const huge = std::numeric_limits<scalar_t>::max() / scalar_t{2};
    auto const tiny = std::numeric_limits<scalar_t>::denorm_min();
    EXPECT_CALL(mock_transition, antiderivative(scalar_t{0.5})).WillOnce(Return(half_integral));
    auto const result = lower_t::construct(huge, tiny, transition_t{&mock_transition});
    EXPECT_EQ(result, std::unexpected{limiter_error_t::log_half_width_not_positive});
}

TEST_F(shaping_transforms_limiter_test_t, positive_upper_plateau_skips_curve_jet)
{
    auto const sut = construct_upper();
    auto const curve_value = std::exp(upper_upper_log() + scalar_t{1});
    auto const input = jet_t{3.0, 7.0};
    EXPECT_CALL(mock_curve, scalar(primal(input))).WillOnce(Return(curve_value));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, input), (jet_t{bound, 0.0}));
}

TEST_F(shaping_transforms_limiter_test_t, upper_identity_probes_scalar_then_evaluates_curve_jet)
{
    auto const sut = construct_upper();
    auto const curve_value = std::exp(upper_lower_log() - scalar_t{1});
    auto const input = jet_t{3.0, 7.0};
    auto const curve_jet = jet_t{curve_value, 11.0};
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(primal(input))).WillOnce(Return(curve_value));
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(curve_jet));
    EXPECT_EQ(sut.apply(curve_t{&mock_curve}, input), curve_jet);
}

TEST_F(shaping_transforms_limiter_test_t, zero_lower_scalar_propagates_nested_failure)
{
    auto const sut = lower_t::construct(0.0, 0.0, transition_t{&mock_transition}).value();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, zero_lower_jet_propagates_nested_failure_without_scalar_probe)
{
    auto const sut = lower_t::construct(0.0, 0.0, transition_t{&mock_transition}).value();
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 5.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 5.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_construction_propagates_integral_failure)
{
    EXPECT_CALL(mock_transition, antiderivative(0.5)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(upper_t::construct(bound, delta_y, transition_t{&mock_transition})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_scalar_propagates_integral_failure)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(bound)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_jet_propagates_integral_failure)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_t{bound, 3.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_applied_scalar_propagates_integral_failure)
{
    auto const sut = construct_upper();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_jet_propagates_transition_value_failure)
{
    auto const sut = construct_upper();
    InSequence sequence;
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(half_integral));
    EXPECT_CALL(mock_transition, value(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_t{bound, 3.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_scalar_propagates_nested_failure)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_jet_scalar_probe_propagates_nested_failure)
{
    auto const sut = construct_upper();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 5.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, upper_jet_propagates_nested_jet_failure)
{
    auto const sut = construct_upper();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_curve, jet((jet_t{3.0, 5.0}))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 5.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_construction_propagates_integral_failure)
{
    EXPECT_CALL(mock_transition, antiderivative(0.5)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(lower_t::construct(bound, delta_y, transition_t{&mock_transition})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_scalar_propagates_integral_failure)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(bound)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_jet_propagates_integral_failure)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_t{bound, 3.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_applied_scalar_propagates_integral_failure)
{
    auto const sut = construct_lower();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_jet_propagates_transition_value_failure)
{
    auto const sut = construct_lower();
    InSequence sequence;
    EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, tolerance))).WillOnce(Return(half_integral));
    EXPECT_CALL(mock_transition, value(DoubleNear(0.5, tolerance))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_t{bound, 3.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_scalar_propagates_nested_failure)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, 3.0)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_jet_scalar_probe_propagates_nested_failure)
{
    auto const sut = construct_lower();
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 5.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_transforms_limiter_test_t, lower_jet_propagates_nested_jet_failure)
{
    auto const sut = construct_lower();
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(bound));
    EXPECT_CALL(mock_curve, jet((jet_t{3.0, 5.0}))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.apply(curve_t{&mock_curve}, jet_t{3.0, 5.0})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

} // namespace
} // namespace crv::shaping::transforms
