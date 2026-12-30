// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_evaluator.hpp"
#include <crv/curves/concepts.hpp>
#include <crv/curves/power_law/power_law.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <concepts>
#include <exception>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>
#include <vector>

namespace crv::shaping {
namespace {

static_assert(std::derived_from<curve_evaluation_exception_t<float_t>, std::runtime_error>);

static_assert(error_name(curve_evaluation_error_t::negative_finite_result) == "negative_finite_result");
static_assert(error_name(curve_evaluation_error_t::negative_infinity) == "negative_infinity");
static_assert(error_name(curve_evaluation_error_t::nan) == "nan");
static_assert(error_name(curve_evaluation_error_t::unexpected_positive_infinity) == "unexpected_positive_infinity");
static_assert(error_name(curve_evaluation_error_t::positive_infinite_primal) == "positive_infinite_primal");
static_assert(error_name(curve_evaluation_error_t::nonfinite_derivative) == "nonfinite_derivative");
static_assert(error_name(curve_evaluation_error_t::nonfinite_input_tangent) == "nonfinite_input_tangent");
static_assert(error_name(curve_evaluation_error_t::input_outside_domain) == "input_outside_domain");

static_assert(operation_name(curve_evaluation_operation_t::evaluation) == "evaluation");
static_assert(operation_name(curve_evaluation_operation_t::limiter) == "limiter");
static_assert(operation_name(curve_evaluation_operation_t::output_validation) == "output_validation");

struct curve_evaluator_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    struct mock_evaluator_t
    {
        virtual ~mock_evaluator_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
        MOCK_METHOD(input_domain_t, input_domain, (), (const, noexcept));
        MOCK_METHOD(std::vector<scalar_t>, critical_points, (), (const));
    };
    StrictMock<mock_evaluator_t> mock_evaluator;

    struct evaluator_t
    {
        using scalar_t = curve_evaluator_test_t::scalar_t;
        using jet_t = curve_evaluator_test_t::jet_t;

        mock_evaluator_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const noexcept -> input_domain_t { return mock->input_domain(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    using curve_evaluator_t = shaping::curve_evaluator_t<evaluator_t>;

    using diagnostic_t = curve_evaluator_t::diagnostic_t;
    using exception_t = curve_evaluator_t::exception_t;

    static_assert(curves::is_curve<curve_evaluator_t, scalar_t>);

    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto input = scalar_t{3};
    static constexpr auto jet_input = jet_t{input, 5.0};
    static constexpr auto domain = input_domain_t{2.0, 7.0};

    static auto failure(curve_evaluation_error_t reason, scalar_t coordinate = input) -> diagnostic_t
    {
        return {.reason = reason, .operation = curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    // expects the domain query that precedes every evaluation
    auto expect_domain() -> void { EXPECT_CALL(mock_evaluator, input_domain).WillOnce(Return(domain)); }

    curve_evaluator_t curve_evaluator{{&mock_evaluator}};
};

TEST_F(curve_evaluator_test_t, input_domain_forwards_to_wrapped_evaluator)
{
    expect_domain();
    EXPECT_EQ(curve_evaluator.input_domain(), domain);
}

TEST_F(curve_evaluator_test_t, critical_points_forward_to_wrapped_evaluator)
{
    auto const points = std::vector<scalar_t>{3.0, 5.0};
    EXPECT_CALL(mock_evaluator, critical_points).WillOnce(Return(points));
    EXPECT_EQ(curve_evaluator.critical_points(), points);
}

struct valid_scalar_test_t : curve_evaluator_test_t, WithParamInterface<curve_evaluator_test_t::scalar_t>
{};

TEST_P(valid_scalar_test_t, returns_output_of_single_evaluation)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, scalar(input)).WillOnce(Return(GetParam()));
    EXPECT_EQ(curve_evaluator(input), GetParam());
}

INSTANTIATE_TEST_SUITE_P(outputs, valid_scalar_test_t, Values(5.0, 0.0, curve_evaluator_test_t::inf_value));

struct valid_jet_test_t : curve_evaluator_test_t, WithParamInterface<curve_evaluator_test_t::jet_t>
{};

TEST_P(valid_jet_test_t, returns_output_of_single_evaluation_without_scalar_probe)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, jet(jet_input)).WillOnce(Return(GetParam()));
    EXPECT_EQ(curve_evaluator(jet_input), GetParam());
}

INSTANTIATE_TEST_SUITE_P(outputs, valid_jet_test_t,
    Values(curve_evaluator_test_t::jet_t{7.0, 11.0}, curve_evaluator_test_t::jet_t{7.0, -11.0},
        curve_evaluator_test_t::jet_t{7.0, 0.0}, curve_evaluator_test_t::jet_t{0.0, 11.0},
        curve_evaluator_test_t::jet_t{0.0, 0.0}));

TEST_F(curve_evaluator_test_t, zero_input_tangent_is_valid)
{
    auto const constant_input = jet_t{input, 0.0};
    auto const output = jet_t{7.0, 0.0};
    expect_domain();
    EXPECT_CALL(mock_evaluator, jet(constant_input)).WillOnce(Return(output));
    EXPECT_EQ(curve_evaluator(constant_input), output);
}

struct domain_boundary_test_t : curve_evaluator_test_t, WithParamInterface<curve_evaluator_test_t::scalar_t>
{};

TEST_P(domain_boundary_test_t, evaluates_scalar_at_boundary)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, scalar(GetParam())).WillOnce(Return(5.0));
    EXPECT_EQ(curve_evaluator(GetParam()), 5.0);
}

TEST_P(domain_boundary_test_t, evaluates_jet_at_boundary)
{
    auto const boundary = jet_t{GetParam(), 1.0};
    auto const output = jet_t{7.0, 11.0};
    expect_domain();
    EXPECT_CALL(mock_evaluator, jet(boundary)).WillOnce(Return(output));
    EXPECT_EQ(curve_evaluator(boundary), output);
}

INSTANTIATE_TEST_SUITE_P(boundaries, domain_boundary_test_t,
    Values(curve_evaluator_test_t::domain.first(), curve_evaluator_test_t::domain.last()));

struct outside_domain_test_t : curve_evaluator_test_t, WithParamInterface<curve_evaluator_test_t::scalar_t>
{
    // compares the coordinate separately, because NaN does not equal itself
    static auto is_domain_failure() -> Matcher<diagnostic_t const&>
    {
        return AllOf(Field(&diagnostic_t::reason, curve_evaluation_error_t::input_outside_domain),
            Field(&diagnostic_t::operation, curve_evaluation_operation_t::evaluation),
            Field(&diagnostic_t::coordinate, NanSensitiveDoubleEq(GetParam())));
    }
};

TEST_P(outside_domain_test_t, scalar_is_rejected_without_evaluating)
{
    expect_domain();
    EXPECT_THAT(
        [&] { static_cast<void>(curve_evaluator(GetParam())); }, throws_diagnostic<diagnostic_t>(is_domain_failure()));
}

TEST_P(outside_domain_test_t, jet_is_rejected_without_evaluating)
{
    expect_domain();
    EXPECT_THAT([&] { static_cast<void>(curve_evaluator(jet_t{GetParam(), 1.0})); },
        throws_diagnostic<diagnostic_t>(is_domain_failure()));
}

TEST_P(outside_domain_test_t, jet_reports_domain_before_input_tangent)
{
    expect_domain();
    EXPECT_THAT([&] { static_cast<void>(curve_evaluator(jet_t{GetParam(), nan_value})); },
        throws_diagnostic<diagnostic_t>(is_domain_failure()));
}

INSTANTIATE_TEST_SUITE_P(inputs, outside_domain_test_t,
    Values(std::nextafter(curve_evaluator_test_t::domain.first(), 0.0),
        std::nextafter(curve_evaluator_test_t::domain.last(), curve_evaluator_test_t::inf_value),
        curve_evaluator_test_t::inf_value, -curve_evaluator_test_t::inf_value, curve_evaluator_test_t::nan_value));

struct nonfinite_input_tangent_test_t : curve_evaluator_test_t, WithParamInterface<curve_evaluator_test_t::scalar_t>
{};

TEST_P(nonfinite_input_tangent_test_t, is_rejected_without_evaluating)
{
    expect_domain();
    EXPECT_THAT([&] { static_cast<void>(curve_evaluator(jet_t{input, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::nonfinite_input_tangent)));
}

INSTANTIATE_TEST_SUITE_P(tangents, nonfinite_input_tangent_test_t,
    Values(curve_evaluator_test_t::inf_value, -curve_evaluator_test_t::inf_value, curve_evaluator_test_t::nan_value));

struct scalar_failure_t
{
    char const* name;
    curve_evaluator_test_t::scalar_t output;
    curve_evaluation_error_t error;
};

scalar_failure_t const scalar_failures[] = {
    {"negative_finite", -5.0, curve_evaluation_error_t::negative_finite_result},
    {"smallest_negative", -std::numeric_limits<float_t>::denorm_min(),
        curve_evaluation_error_t::negative_finite_result},
    {"negative_infinity", -curve_evaluator_test_t::inf_value, curve_evaluation_error_t::negative_infinity},
    {"nan", curve_evaluator_test_t::nan_value, curve_evaluation_error_t::nan},
};

struct scalar_failure_test_t : curve_evaluator_test_t, WithParamInterface<scalar_failure_t>
{};

TEST_P(scalar_failure_test_t, reports_reason_and_input)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, scalar(input)).WillOnce(Return(GetParam().output));
    EXPECT_THAT(
        [&] { static_cast<void>(curve_evaluator(input)); }, throws_diagnostic<diagnostic_t>(failure(GetParam().error)));
}

INSTANTIATE_TEST_SUITE_P(
    outputs, scalar_failure_test_t, ValuesIn(scalar_failures), test_name_generator_t<scalar_failure_t>{});

struct jet_failure_t
{
    char const* name;
    curve_evaluator_test_t::jet_t output;
    curve_evaluation_error_t error;
};

struct jet_failure_test_t : curve_evaluator_test_t, WithParamInterface<jet_failure_t>
{};

TEST_P(jet_failure_test_t, reports_reason_and_input)
{
    auto const& test = GetParam();
    expect_domain();
    EXPECT_CALL(mock_evaluator, jet(jet_input)).WillOnce(Return(test.output));
    EXPECT_THAT(
        [&] { static_cast<void>(curve_evaluator(jet_input)); }, throws_diagnostic<diagnostic_t>(failure(test.error)));
}

INSTANTIATE_TEST_SUITE_P(output, jet_failure_test_t,
    Values(jet_failure_t{"negative_finite_primal", {-7.0, 11.0}, curve_evaluation_error_t::negative_finite_result},
        jet_failure_t{"negative_infinite_primal", {-curve_evaluator_test_t::inf_value, 11.0},
            curve_evaluation_error_t::negative_infinity},
        jet_failure_t{"nan_primal", {curve_evaluator_test_t::nan_value, 11.0}, curve_evaluation_error_t::nan},
        jet_failure_t{"positive_infinite_primal", {curve_evaluator_test_t::inf_value, 11.0},
            curve_evaluation_error_t::positive_infinite_primal},
        jet_failure_t{"positive_infinite_tangent", {7.0, curve_evaluator_test_t::inf_value},
            curve_evaluation_error_t::nonfinite_derivative},
        jet_failure_t{"negative_infinite_tangent", {7.0, -curve_evaluator_test_t::inf_value},
            curve_evaluation_error_t::nonfinite_derivative},
        jet_failure_t{
            "nan_tangent", {7.0, curve_evaluator_test_t::nan_value}, curve_evaluation_error_t::nonfinite_derivative}),
    test_name_generator_t<jet_failure_t>{});

INSTANTIATE_TEST_SUITE_P(primal_precedence, jet_failure_test_t,
    Values(jet_failure_t{"negative_finite_primal", {-7.0, curve_evaluator_test_t::nan_value},
               curve_evaluation_error_t::negative_finite_result},
        jet_failure_t{"negative_infinite_primal",
            {-curve_evaluator_test_t::inf_value, curve_evaluator_test_t::inf_value},
            curve_evaluation_error_t::negative_infinity},
        jet_failure_t{"nan_primal", {curve_evaluator_test_t::nan_value, -curve_evaluator_test_t::inf_value},
            curve_evaluation_error_t::nan},
        jet_failure_t{"positive_infinite_primal",
            {curve_evaluator_test_t::inf_value, curve_evaluator_test_t::nan_value},
            curve_evaluation_error_t::positive_infinite_primal}),
    test_name_generator_t<jet_failure_t>{});

TEST_F(curve_evaluator_test_t, failure_describes_itself_through_standard_base)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, scalar(input)).WillOnce(Return(nan_value));
    EXPECT_THAT([&] { static_cast<void>(curve_evaluator(input)); },
        ThrowsMessage<std::exception>("curve evaluation failed: nan at input 3"));
}

TEST_F(curve_evaluator_test_t, recovers_after_failure)
{
    EXPECT_CALL(mock_evaluator, input_domain).Times(2).WillRepeatedly(Return(domain));
    EXPECT_CALL(mock_evaluator, scalar(input)).WillOnce(Return(nan_value)).WillOnce(Return(5.0));
    EXPECT_THROW(static_cast<void>(curve_evaluator(input)), exception_t);
    EXPECT_EQ(curve_evaluator(input), 5.0);
}

struct foreign_exception_t
{
    int_t code;

    constexpr auto operator==(foreign_exception_t const&) const noexcept -> bool = default;
};

constexpr auto foreign_failure = foreign_exception_t{73};

TEST_F(curve_evaluator_test_t, propagates_foreign_scalar_exception_unchanged)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, scalar(input)).WillOnce(Throw(foreign_failure));
    EXPECT_THAT([&] { static_cast<void>(curve_evaluator(input)); }, Throws<foreign_exception_t>(Eq(foreign_failure)));
}

TEST_F(curve_evaluator_test_t, propagates_foreign_jet_exception_unchanged)
{
    expect_domain();
    EXPECT_CALL(mock_evaluator, jet(jet_input)).WillOnce(Throw(foreign_failure));
    EXPECT_THAT(
        [&] { static_cast<void>(curve_evaluator(jet_input)); }, Throws<foreign_exception_t>(Eq(foreign_failure)));
}

struct curve_evaluator_power_law_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using power_law_t = curves::power_law_t<scalar_t>;
    using params_t = power_law_t::params_t;

    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;

    static auto failure(curve_evaluation_error_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {.reason = reason, .operation = curve_evaluation_operation_t::evaluation, .coordinate = coordinate};
    }

    curve_evaluator_t<power_law_t> curve{power_law_t::construct(params_t{.unit_speed = 1.0, .power = 0.5}).value()};
};

TEST_F(curve_evaluator_power_law_integration_test_t, scalar_origin_is_valid)
{
    EXPECT_EQ(curve(scalar_t{0}), scalar_t{0});
}

struct singular_power_law_jet_test_t : curve_evaluator_power_law_integration_test_t,
                                       WithParamInterface<curve_evaluator_power_law_integration_test_t::scalar_t>
{};

TEST_P(singular_power_law_jet_test_t, origin_has_nonfinite_derivative)
{
    EXPECT_THAT([&] { static_cast<void>(curve(jet_t{0.0, GetParam()})); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::nonfinite_derivative, 0.0)));
}

INSTANTIATE_TEST_SUITE_P(origin, singular_power_law_jet_test_t, Values(1.0, -1.0, 0.0));

TEST_F(curve_evaluator_power_law_integration_test_t, away_from_origin_returns_finite_jet)
{
    EXPECT_EQ(curve(jet_t{1.0, 1.0}), (jet_t{1.0, 0.5}));
}

TEST_F(curve_evaluator_power_law_integration_test_t, overflowing_scalar_remains_valid_evidence)
{
    auto const overflowing_curve
        = curve_evaluator_t{power_law_t::construct(params_t{.unit_speed = 1.0, .power = 1024.0}).value()};
    EXPECT_EQ(overflowing_curve(scalar_t{4}), std::numeric_limits<scalar_t>::infinity());
}

TEST_F(curve_evaluator_power_law_integration_test_t, overflowing_jet_is_rejected)
{
    auto const overflowing_curve
        = curve_evaluator_t{power_law_t::construct(params_t{.unit_speed = 1.0, .power = 1024.0}).value()};
    EXPECT_THAT([&] { static_cast<void>(overflowing_curve(jet_t{4.0, 1.0})); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::positive_infinite_primal, 4.0)));
}

// the power law itself asserts on negative input, so the domain check has to come first
TEST_F(curve_evaluator_power_law_integration_test_t, negative_input_is_a_domain_failure)
{
    EXPECT_THAT([&] { static_cast<void>(curve(scalar_t{-1})); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::input_outside_domain, -1.0)));
}

} // namespace
} // namespace crv::shaping
