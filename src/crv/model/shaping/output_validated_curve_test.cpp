// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "output_validated_curve.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <exception>
#include <gmock/gmock.h>
#include <limits>

namespace crv::shaping {
namespace {

struct output_validated_curve_test_t : Test
{
    struct foreign_exception_t
    {
        int_t code;

        constexpr auto operator==(foreign_exception_t const&) const noexcept -> bool = default;
    };
    static constexpr auto foreign_failure = foreign_exception_t{73};

    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
        MOCK_METHOD(std::vector<scalar_t>, critical_points, (), (const));
        MOCK_METHOD(input_domain_t, input_domain, (), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        using scalar_t = output_validated_curve_test_t::scalar_t;
        mock_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> input_domain_t { return mock->input_domain(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    using sut_t = output_validated_curve_t<curve_t>;
    using diagnostic_t = sut_t::diagnostic_t;

    static_assert(curves::is_curve<sut_t, scalar_t>);

    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto tolerance = scalar_t{0.25};
    static constexpr auto input = scalar_t{3};
    static constexpr auto jet_input = jet_t{input, 5.0};

    static auto failure(curve_evaluation_error_t reason) -> diagnostic_t
    {
        return {.reason = reason, .operation = curve_evaluation_operation_t::output_validation, .coordinate = input};
    }

    sut_t sut{curve_t{&mock_curve}, tolerance};
};

struct accepted_scalar_test_t : output_validated_curve_test_t,
                                WithParamInterface<output_validated_curve_test_t::scalar_t>
{};

TEST_P(accepted_scalar_test_t, returns_scalar_unchanged)
{
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(Return(GetParam()));
    EXPECT_EQ(sut(input), GetParam());
}

TEST_P(accepted_scalar_test_t, returns_jet_unchanged)
{
    auto const output = jet_t{GetParam(), 11.0};
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Return(output));
    EXPECT_EQ(sut(jet_input), output);
}

INSTANTIATE_TEST_SUITE_P(outputs, accepted_scalar_test_t,
    Values(7.0, 0.0, output_validated_curve_test_t::max_value, -0.125, -output_validated_curve_test_t::tolerance));

struct accepted_tangent_test_t : output_validated_curve_test_t,
                                 WithParamInterface<output_validated_curve_test_t::scalar_t>
{};

TEST_P(accepted_tangent_test_t, returns_finite_tangent_unchanged)
{
    auto const output = jet_t{7.0, GetParam()};
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Return(output));
    EXPECT_EQ(sut(jet_input), output);
}

INSTANTIATE_TEST_SUITE_P(tangents, accepted_tangent_test_t,
    Values(0.0, -11.0, output_validated_curve_test_t::max_value, -output_validated_curve_test_t::max_value));

struct rejected_primal_case_t
{
    char const* name;
    output_validated_curve_test_t::scalar_t output;
    curve_evaluation_error_t reason;
};

rejected_primal_case_t const rejected_primal_cases[] = {
    {"just_beyond_tolerance",
        std::nextafter(-output_validated_curve_test_t::tolerance, -output_validated_curve_test_t::inf_value),
        curve_evaluation_error_t::negative_finite_result},
    {"lowest", -output_validated_curve_test_t::max_value, curve_evaluation_error_t::negative_finite_result},
    {"negative_infinity", -output_validated_curve_test_t::inf_value, curve_evaluation_error_t::negative_infinity},
    {"positive_infinity", output_validated_curve_test_t::inf_value, curve_evaluation_error_t::positive_infinite_primal},
    {"nan", output_validated_curve_test_t::nan_value, curve_evaluation_error_t::nan},
};

struct rejected_primal_test_t : output_validated_curve_test_t, WithParamInterface<rejected_primal_case_t>
{};

TEST_P(rejected_primal_test_t, scalar_reports_reason_and_input)
{
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(Return(GetParam().output));
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, throws_diagnostic<diagnostic_t>(failure(GetParam().reason)));
}

TEST_P(rejected_primal_test_t, jet_reports_reason_and_input)
{
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Return(jet_t{GetParam().output, 11.0}));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_input)); }, throws_diagnostic<diagnostic_t>(failure(GetParam().reason)));
}

TEST_P(rejected_primal_test_t, jet_reports_primal_before_tangent)
{
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Return(jet_t{GetParam().output, nan_value}));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_input)); }, throws_diagnostic<diagnostic_t>(failure(GetParam().reason)));
}

INSTANTIATE_TEST_SUITE_P(
    outputs, rejected_primal_test_t, ValuesIn(rejected_primal_cases), test_name_generator_t<rejected_primal_case_t>{});

struct rejected_tangent_test_t : output_validated_curve_test_t,
                                 WithParamInterface<output_validated_curve_test_t::scalar_t>
{};

TEST_P(rejected_tangent_test_t, finite_primal_reports_nonfinite_derivative)
{
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Return(jet_t{7.0, GetParam()}));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_input)); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::nonfinite_derivative)));
}

INSTANTIATE_TEST_SUITE_P(tangents, rejected_tangent_test_t,
    Values(output_validated_curve_test_t::inf_value, -output_validated_curve_test_t::inf_value,
        output_validated_curve_test_t::nan_value));

TEST_F(output_validated_curve_test_t, zero_tolerance_rejects_smallest_negative_output)
{
    auto const strict = sut_t{curve_t{&mock_curve}, 0.0};
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(Return(-std::numeric_limits<scalar_t>::denorm_min()));
    EXPECT_THAT([&] { static_cast<void>(strict(input)); },
        throws_diagnostic<diagnostic_t>(failure(curve_evaluation_error_t::negative_finite_result)));
}

TEST_F(output_validated_curve_test_t, failure_describes_itself_through_standard_base)
{
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(Return(inf_value));
    EXPECT_THAT([&] { static_cast<void>(sut(input)); },
        ThrowsMessage<std::exception>("curve output_validation failed: positive_infinite_primal at input 3"));
}

TEST_F(output_validated_curve_test_t, forwards_nested_domain)
{
    auto const domain = input_domain_t{13.0, 17.0};
    EXPECT_CALL(mock_curve, input_domain).WillOnce(Return(domain));
    EXPECT_EQ(sut.input_domain(), domain);
}

TEST_F(output_validated_curve_test_t, forwards_nested_critical_points)
{
    auto const points = std::vector<scalar_t>{2.0, 5.0};
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(points));
    EXPECT_EQ(sut.critical_points(), points);
}

TEST_F(output_validated_curve_test_t, propagates_nested_scalar_failure_unchanged)
{
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(Throw(foreign_failure));
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, Throws<foreign_exception_t>(Eq(foreign_failure)));
}

TEST_F(output_validated_curve_test_t, propagates_nested_jet_failure_unchanged)
{
    EXPECT_CALL(mock_curve, jet(jet_input)).WillOnce(Throw(foreign_failure));
    EXPECT_THAT([&] { static_cast<void>(sut(jet_input)); }, Throws<foreign_exception_t>(Eq(foreign_failure)));
}

TEST_F(output_validated_curve_test_t, preserves_nested_evaluation_diagnostic)
{
    auto const nested = diagnostic_t{
        .reason = curve_evaluation_error_t::nan,
        .operation = curve_evaluation_operation_t::evaluation,
        .coordinate = 2.0,
    };
    EXPECT_CALL(mock_curve, scalar(input)).WillOnce(throw_diagnostic_t{nested});
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, throws_diagnostic<diagnostic_t>(nested));
}

} // namespace
} // namespace crv::shaping
