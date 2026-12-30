// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "shaped_curve.hpp"
#include <crv/math/jet/jet.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::shaping {
namespace {

struct shaping_composite_curve_test_t : Test
{
    using real_t = float_t;

    using jet_t = crv::jet_t<real_t>;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    struct mock_callable_t
    {
        virtual ~mock_callable_t() = default;
        MOCK_METHOD(real_t, call_const, (real_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_callable_t> mock_in;
    StrictMock<mock_callable_t> mock_curve;
    StrictMock<mock_callable_t> mock_out;

    struct callable_t
    {
        mock_callable_t* mock;
        auto operator()(real_t value) const -> real_t { return mock->call_const(value); }
        auto operator()(jet_t value) const -> jet_t { return mock->jet(value); }
    };

    using sut_t = shaped_curve_t<callable_t, callable_t, callable_t>;
    sut_t sut{.in = {&mock_in}, .curve = {&mock_curve}, .out = {&mock_out}};
};

TEST_F(shaping_composite_curve_test_t, transforms_compose_inside_out)
{
    auto const value = 3.0;
    auto const expected_in_result = 5.0;
    auto const expected_curve_result = 7.0;
    auto const expected = 11.0;

    EXPECT_CALL(mock_in, call_const(value)).WillOnce(Return(expected_in_result));
    EXPECT_CALL(mock_curve, call_const(expected_in_result)).WillOnce(Return(expected_curve_result));
    EXPECT_CALL(mock_out, call_const(expected_curve_result)).WillOnce(Return(expected));

    auto const actual = sut(value);

    EXPECT_EQ(expected, actual);
}

TEST_F(shaping_composite_curve_test_t, scalar_propagates_in_failure)
{
    EXPECT_CALL(mock_in, call_const(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(3.0)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_composite_curve_test_t, scalar_propagates_curve_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_in, call_const(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_curve, call_const(5.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(3.0)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_composite_curve_test_t, scalar_propagates_out_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_in, call_const(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_curve, call_const(5.0)).WillOnce(Return(7.0));
    EXPECT_CALL(mock_out, call_const(7.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut(3.0)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_composite_curve_test_t, jet_propagates_in_failure)
{
    EXPECT_CALL(mock_in, jet(jet_t{3.0, 5.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_composite_curve_test_t, jet_propagates_curve_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_in, jet(jet_t{3.0, 5.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_curve, jet(jet_t{7.0, 11.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_composite_curve_test_t, jet_propagates_out_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_in, jet(jet_t{3.0, 5.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_curve, jet(jet_t{7.0, 11.0})).WillOnce(Return(jet_t{13.0, 17.0}));
    EXPECT_CALL(mock_out, jet(jet_t{13.0, 17.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

} // namespace
} // namespace crv::shaping
