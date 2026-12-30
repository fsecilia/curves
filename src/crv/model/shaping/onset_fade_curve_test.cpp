// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "onset_fade_curve.hpp"
#include <crv/math/jet/jet.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::shaping {
namespace {

struct shaping_onset_fade_curve_test_t : Test
{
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
        using scalar_t = shaping_onset_fade_curve_test_t::scalar_t;

        mock_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> input_domain_t { return mock->input_domain(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    static_assert(curves::is_curve<curve_t, scalar_t>);

    struct mock_transform_t
    {
        virtual ~mock_transform_t() = default;
        MOCK_METHOD(scalar_t, scalar_apply, (mock_curve_t const*, scalar_t), (const));
        MOCK_METHOD(jet_t, jet_apply, (mock_curve_t const*, jet_t), (const));
        MOCK_METHOD(std::vector<scalar_t>, critical_points, (), (const));
    };
    StrictMock<mock_transform_t> mock_transform;

    struct transform_t
    {
        mock_transform_t* mock;

        [[nodiscard]] auto apply(curve_t const& curve, scalar_t input) const -> scalar_t
        {
            return mock->scalar_apply(curve.mock, input);
        }
        [[nodiscard]] auto apply(curve_t const& curve, jet_t input) const -> jet_t
        {
            return mock->jet_apply(curve.mock, input);
        }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    using sut_t = onset_fade_curve_t<transform_t, curve_t>;
    static_assert(curves::is_curve<sut_t, scalar_t>);

    sut_t const sut{transform_t{&mock_transform}, curve_t{&mock_curve}};

    auto expect_input_domain() -> void
    {
        EXPECT_CALL(mock_curve, input_domain()).WillRepeatedly(Return(input_domain_t::full()));
    }
};

TEST_F(shaping_onset_fade_curve_test_t, applies_transform_to_curve_at_scalar)
{
    expect_input_domain();
    EXPECT_CALL(mock_transform, scalar_apply(&mock_curve, 3.0)).WillOnce(Return(7.0));
    EXPECT_EQ(sut(3.0), 7.0);
}

TEST_F(shaping_onset_fade_curve_test_t, applies_transform_to_curve_at_jet)
{
    auto const input = jet_t{3.0, 5.0};
    auto const expected = jet_t{7.0, 11.0};
    expect_input_domain();
    EXPECT_CALL(mock_transform, jet_apply(&mock_curve, input)).WillOnce(Return(expected));
    EXPECT_EQ(sut(input), expected);
}

TEST_F(shaping_onset_fade_curve_test_t, keeps_nested_input_domain)
{
    auto const expected = input_domain_t{2.0, 7.0};
    EXPECT_CALL(mock_curve, input_domain()).WillOnce(Return(expected));
    EXPECT_EQ(sut.input_domain(), expected);
}

// 2.5 lies between the structural points, and 3 repeats one of them
TEST_F(shaping_onset_fade_curve_test_t, keeps_every_nested_critical_point)
{
    EXPECT_CALL(mock_transform, critical_points()).WillOnce(Return(std::vector<scalar_t>{2.0, 3.0}));
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(std::vector<scalar_t>{2.5, 3.0, 9.0}));
    EXPECT_EQ(sut.critical_points(), (std::vector<scalar_t>{2.0, 3.0, 2.5, 3.0, 9.0}));
}

TEST_F(shaping_onset_fade_curve_test_t, rejects_nonfinite_structural_point)
{
    EXPECT_CALL(mock_transform, critical_points())
        .WillOnce(Return(std::vector<scalar_t>{2.0, std::numeric_limits<scalar_t>::infinity()}));
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        throws_diagnostic<critical_point_error_t>(critical_point_error_t{
            .reason = critical_point_error_reason_t::positive_infinity,
            .origin = critical_point_origin_t::structural,
            .index = 1,
        }));
}

TEST_F(shaping_onset_fade_curve_test_t, rejects_nonfinite_nested_point)
{
    EXPECT_CALL(mock_transform, critical_points()).WillOnce(Return(std::vector<scalar_t>{2.0, 3.0}));
    EXPECT_CALL(mock_curve, critical_points())
        .WillOnce(Return(std::vector<scalar_t>{std::numeric_limits<scalar_t>::quiet_NaN()}));
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        throws_diagnostic<critical_point_error_t>(critical_point_error_t{
            .reason = critical_point_error_reason_t::nan,
            .origin = critical_point_origin_t::nested,
            .index = 0,
        }));
}

} // namespace
} // namespace crv::shaping
