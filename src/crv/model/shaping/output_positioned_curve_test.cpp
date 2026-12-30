// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "output_positioned_curve.hpp"
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <vector>

namespace crv::shaping {
namespace {

struct output_positioned_curve_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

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
        using scalar_t = output_positioned_curve_test_t::scalar_t;
        mock_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> curves::input_domain_t<scalar_t> { return mock->input_domain(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    struct mock_transform_t
    {
        virtual ~mock_transform_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_transform_t> mock_transform;

    struct transform_t
    {
        mock_transform_t* mock;
        [[nodiscard]] auto apply(scalar_t output) const -> scalar_t { return mock->scalar(output); }
        [[nodiscard]] auto apply(jet_t output) const -> jet_t { return mock->jet(output); }
    };

    static_assert(curves::is_curve<curve_t, scalar_t>);

    static_assert(curves::is_curve<output_positioned_curve_t<transform_t, curve_t>, scalar_t>);

    output_positioned_curve_t<transform_t, curve_t> sut{{&mock_transform}, {&mock_curve}};
};

TEST_F(output_positioned_curve_test_t, positions_nested_scalar_output)
{
    EXPECT_CALL(mock_curve, scalar(3.0)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_transform, scalar(5.0)).WillOnce(Return(7.0));
    EXPECT_EQ(sut(3.0), 7.0);
}

TEST_F(output_positioned_curve_test_t, positions_nested_jet_output)
{
    auto const input = jet_t{3.0, 5.0};
    auto const nested = jet_t{7.0, 11.0};
    auto const expected = jet_t{13.0, 17.0};
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(nested));
    EXPECT_CALL(mock_transform, jet(nested)).WillOnce(Return(expected));
    EXPECT_EQ(sut(input), expected);
}

TEST_F(output_positioned_curve_test_t, forwards_nested_domain)
{
    EXPECT_CALL(mock_curve, input_domain()).WillOnce(Return(input_domain_t{13.0, 17.0}));
    EXPECT_EQ(sut.input_domain(), (input_domain_t{13.0, 17.0}));
}

TEST_F(output_positioned_curve_test_t, forwards_nested_critical_points)
{
    auto const points = std::vector<scalar_t>{2.0, 5.0};
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(points));
    EXPECT_EQ(sut.critical_points(), points);
}

TEST_F(output_positioned_curve_test_t, propagates_curve_scalar_failure)
{
    EXPECT_CALL(mock_curve, scalar(scalar_t{3})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(scalar_t{3})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(output_positioned_curve_test_t, propagates_transform_scalar_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, scalar(scalar_t{3})).WillOnce(Return(scalar_t{5}));
    EXPECT_CALL(mock_transform, scalar(scalar_t{5})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(scalar_t{3})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(output_positioned_curve_test_t, propagates_curve_jet_failure)
{
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 5.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(output_positioned_curve_test_t, propagates_transform_jet_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, jet(jet_t{3.0, 5.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_transform, jet(jet_t{7.0, 11.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(output_positioned_curve_test_t, propagates_nested_domain_failure)
{
    EXPECT_CALL(mock_curve, input_domain()).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut.input_domain()); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(output_positioned_curve_test_t, propagates_nested_critical_points_failure)
{
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

} // namespace
} // namespace crv::shaping
