// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "segment.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::spline {
namespace {

struct segment_validator_test_t : Test
{
    using x_t = fixed_t<int64_t, 0>;
    using y_t = fixed_t<int64_t, 0>;
    using traits_t = traits_t<unpacked_field_t<int64_t>, y_t>;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using bounds_t = integer_interval_t<int64_t>;
    using aligned_bounds_t = integer_interval_t<int128_t>;

    struct mock_propagator_t
    {
        virtual ~mock_propagator_t() = default;
        MOCK_METHOD(bool, try_apply, (bounds_t&, int64_t, int_t, int64_t), (const, noexcept));
        MOCK_METHOD(bool, try_align, (bounds_t, int_t, aligned_bounds_t&), (const, noexcept));
    };
    StrictMock<mock_propagator_t> mock_propagator;

    struct propagator_t
    {
        mock_propagator_t* mock;
        auto try_apply(bounds_t& bounds, int64_t coefficient, int_t shift, int64_t width) const noexcept -> bool
        {
            return mock->try_apply(bounds, coefficient, shift, width);
        }
        auto try_align(bounds_t bounds, int_t shift, aligned_bounds_t& result) const noexcept -> bool
        {
            return mock->try_align(bounds, shift, result);
        }
    };

    struct mock_segment_t
    {
        virtual ~mock_segment_t() = default;
        MOCK_METHOD(unpacked_segment_t, unpacked_segment, (), (const, noexcept));
    };
    StrictMock<mock_segment_t> mock_segment;

    using sut_t = segment_validator_t<traits_t, x_t, y_t, propagator_t>;
    sut_t sut{.propagate = {&mock_propagator}};

    static constexpr unpacked_segment_t unpacked{
        .d = {.significand = 3, .shift = 1},
        .c = {.significand = -5, .shift = 2},
        .b = {.significand = 9, .shift = -1},
        .g0 = y_t::literal(15),
    };
    static constexpr auto width = x_t::literal(23);
    static constexpr auto first = bounds_t{-5, 7};
    static constexpr auto second = bounds_t{-11, 13};

    auto expect_first_step(bool success) -> void
    {
        EXPECT_CALL(mock_propagator, try_apply(Eq(bounds_t{3, 3}), -5, 1, width.value))
            .WillOnce(DoAll(SetArgReferee<0>(first), Return(success)));
    }

    auto expect_second_step(bool success) -> void
    {
        EXPECT_CALL(mock_propagator, try_apply(Eq(first), 9, 2, width.value))
            .WillOnce(DoAll(SetArgReferee<0>(second), Return(success)));
    }

    auto expect_alignment(aligned_bounds_t aligned, bool success = true) -> void
    {
        EXPECT_CALL(mock_propagator, try_align(second, -1, Eq(aligned_bounds_t{})))
            .WillOnce(DoAll(SetArgReferee<2>(aligned), Return(success)));
    }
};

TEST_F(segment_validator_test_t, rejects_negative_width)
{
    EXPECT_FALSE(sut(unpacked, x_t::literal(-1), x_t{}));
}

TEST_F(segment_validator_test_t, rejects_negative_origin)
{
    EXPECT_FALSE(sut(unpacked, width, x_t::literal(-1)));
}

TEST_F(segment_validator_test_t, rejects_unrepresentable_endpoint)
{
    EXPECT_FALSE(sut(unpacked, width, max<x_t>()));
}

TEST_F(segment_validator_test_t, rejects_failed_first_step)
{
    expect_first_step(false);
    EXPECT_FALSE(sut(unpacked, width, x_t{}));
}

TEST_F(segment_validator_test_t, rejects_failed_second_step)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(false);
    EXPECT_FALSE(sut(unpacked, width, x_t{}));
}

TEST_F(segment_validator_test_t, rejects_failed_alignment)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({}, false);
    EXPECT_FALSE(sut(unpacked, width, x_t{}));
}

TEST_F(segment_validator_test_t, accepts_aligned_origin_segment)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({-22, 26});
    EXPECT_TRUE(sut(unpacked, width, x_t{}));
}

TEST_F(segment_validator_test_t, accepts_representable_nonzero_origin_correction)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({-22, 26});
    EXPECT_TRUE(sut(unpacked, width, x_t::literal(17)));
}

TEST_F(segment_validator_test_t, rejects_unrepresentable_positive_correction)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({min<int64_t>(), 0});
    EXPECT_FALSE(sut(unpacked, width, x_t::literal(17)));
}

TEST_F(segment_validator_test_t, rejects_unrepresentable_negative_correction)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({0, max<int64_t>()});
    auto segment = unpacked;
    segment.g0 = y_t::literal(-15);
    EXPECT_FALSE(sut(segment, width, x_t::literal(17)));
}

TEST_F(segment_validator_test_t, accepts_representable_correction_after_saturation)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({0, int128_t{max<int64_t>()} + 1});
    EXPECT_TRUE(sut(unpacked, width, x_t::literal(17)));
}

TEST_F(segment_validator_test_t, validates_the_unpacked_segment)
{
    InSequence sequence;
    EXPECT_CALL(mock_segment, unpacked_segment()).WillOnce(Return(unpacked));
    expect_first_step(true);
    expect_second_step(true);
    expect_alignment({-22, 26});
    EXPECT_TRUE(sut(mock_segment, width, x_t::literal(17)));
}

} // namespace
} // namespace crv::spline
