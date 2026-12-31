// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "transfer_sample.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

struct transfer_sample_exception_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = jet_t<scalar_t>;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{83};

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(scalar_t, transfer, (scalar_t), (const));
        MOCK_METHOD(jet_t, transfer, (jet_t), (const));
    };
    StrictMock<mock_target_t> mock_target;
};

TEST_F(transfer_sample_exception_test_t, scalar_sample_preserves_input_and_result)
{
    EXPECT_CALL(mock_target, transfer(TypedEq<scalar_t>(3.0))).WillOnce(Return(7.0));
    EXPECT_EQ(sample_transfer(mock_target, 3.0), (function_sample_t<scalar_t>{.x = 3.0, .y = 7.0}));
}

TEST_F(transfer_sample_exception_test_t, jet_sample_preserves_coordinate_and_result)
{
    auto const x = jet_t{3.0, 2.0};
    auto const y = jet_t{7.0, 11.0};
    EXPECT_CALL(mock_target, transfer(TypedEq<jet_t>(x))).WillOnce(Return(y));
    EXPECT_EQ(sample_transfer(mock_target, x), (function_sample_t<jet_t>{.x = x.f, .y = y}));
}

TEST_F(transfer_sample_exception_test_t, scalar_sample_propagates_exception)
{
    EXPECT_CALL(mock_target, transfer(TypedEq<scalar_t>(3.0))).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { sample_transfer(mock_target, 3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(transfer_sample_exception_test_t, jet_sample_propagates_exception)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_target, transfer(TypedEq<jet_t>(x))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sample_transfer(mock_target, x); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(transfer_sample_exception_test_t, jet_sample_accepts_signed_and_zero_results)
{
    auto const x = jet_t{3.0, 0.0};
    auto const y = jet_t{-7.0, 0.0};
    EXPECT_CALL(mock_target, transfer(TypedEq<jet_t>(x))).WillOnce(Return(y));
    EXPECT_EQ(sample_transfer(mock_target, x), (function_sample_t<jet_t>{.x = x.f, .y = y}));
}

struct nonfinite_sample_case_t
{
    char const* name;
    float_t value;
};

// the mock breaks the finite-result promise that the project's own targets make
struct transfer_sample_admission_test_t : transfer_sample_exception_test_t, WithParamInterface<nonfinite_sample_case_t>
{
    using error_t = target::curve_target_error_t<scalar_t>;

    static auto throws_error(target::curve_target_error_reason_t reason, target::curve_target_operation_t operation)
    {
        return throws_diagnostic<error_t>(error_t{.reason = reason, .operation = operation, .coordinate = 3.0});
    }
};

TEST_P(transfer_sample_admission_test_t, rejects_scalar)
{
    EXPECT_CALL(mock_target, transfer(TypedEq<scalar_t>(3.0))).WillOnce(Return(GetParam().value));
    EXPECT_THAT([&] { sample_transfer(mock_target, 3.0); },
        throws_error(
            target::curve_target_error_reason_t::primal_not_finite, target::curve_target_operation_t::transfer));
}

TEST_P(transfer_sample_admission_test_t, rejects_jet_primal)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_target, transfer(TypedEq<jet_t>(x))).WillOnce(Return(jet_t{GetParam().value, 11.0}));
    EXPECT_THAT([&] { sample_transfer(mock_target, x); },
        throws_error(
            target::curve_target_error_reason_t::primal_not_finite, target::curve_target_operation_t::transfer_jet));
}

TEST_P(transfer_sample_admission_test_t, rejects_jet_tangent)
{
    auto const x = jet_t{3.0, 2.0};
    EXPECT_CALL(mock_target, transfer(TypedEq<jet_t>(x))).WillOnce(Return(jet_t{7.0, GetParam().value}));
    EXPECT_THAT([&] { sample_transfer(mock_target, x); },
        throws_error(
            target::curve_target_error_reason_t::tangent_not_finite, target::curve_target_operation_t::transfer_jet));
}

nonfinite_sample_case_t const nonfinite_sample_cases[] = {
    {"nan", std::numeric_limits<float_t>::quiet_NaN()},
    {"positive_infinity", std::numeric_limits<float_t>::infinity()},
    {"negative_infinity", -std::numeric_limits<float_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, transfer_sample_admission_test_t, ValuesIn(nonfinite_sample_cases),
    test_name_generator_t<nonfinite_sample_case_t>{});

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

// coordinates come from fixed geometry, so a nonfinite one is a logic error
TEST_F(transfer_sample_exception_test_t, scalar_sample_requires_finite_input)
{
    EXPECT_DEBUG_DEATH(sample_transfer(mock_target, std::numeric_limits<scalar_t>::infinity()), "input must be finite");
}

TEST_F(transfer_sample_exception_test_t, jet_sample_requires_finite_input_tangent)
{
    EXPECT_DEBUG_DEATH(
        sample_transfer(mock_target, jet_t{3.0, std::numeric_limits<scalar_t>::infinity()}), "input must be finite");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::spline
