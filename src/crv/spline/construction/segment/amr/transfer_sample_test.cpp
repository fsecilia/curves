// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "transfer_sample.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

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

} // namespace
} // namespace crv::spline
