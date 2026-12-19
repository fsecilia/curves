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
        MOCK_METHOD(bool, try_apply, (bounds_t&, int64_t, int_t, bounds_t), (const, noexcept));
        MOCK_METHOD(bool, try_align, (bounds_t, int_t, aligned_bounds_t&), (const, noexcept));
        MOCK_METHOD(bool, try_weight, (bounds_t, int_t, bounds_t, aligned_bounds_t&), (const, noexcept));
    };
    StrictMock<mock_propagator_t> mock_propagator;

    struct propagator_t
    {
        mock_propagator_t* mock;
        auto try_apply(bounds_t& bounds, int64_t coefficient, int_t shift, bounds_t coordinates) const noexcept -> bool
        {
            return mock->try_apply(bounds, coefficient, shift, coordinates);
        }
        auto try_align(bounds_t bounds, int_t shift, aligned_bounds_t& result) const noexcept -> bool
        {
            return mock->try_align(bounds, shift, result);
        }
        auto try_weight(bounds_t bounds, int_t shift, bounds_t coordinates, aligned_bounds_t& result) const noexcept
            -> bool
        {
            return mock->try_weight(bounds, shift, coordinates, result);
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
    static constexpr auto origin = x_t::literal(17);
    static constexpr auto whole = bounds_t{0, width.value};
    static constexpr auto first = bounds_t{-5, 7};
    static constexpr auto second = bounds_t{-11, 13};
    static constexpr auto anchor = int128_t{15} * 17;
    static constexpr auto upper_limit = int128_t{max<int64_t>()} - 2;
    static constexpr auto lower_limit = int128_t{min<int64_t>()} + 2;

    auto expect_first_step(bool success, bounds_t coordinates = whole) -> void
    {
        EXPECT_CALL(mock_propagator, try_apply(Eq(bounds_t{3, 3}), -5, 1, coordinates))
            .WillOnce(DoAll(SetArgReferee<0>(first), Return(success)));
    }

    auto expect_second_step(bool success, bounds_t coordinates = whole, bounds_t result = second) -> void
    {
        EXPECT_CALL(mock_propagator, try_apply(Eq(first), 9, 2, coordinates))
            .WillOnce(DoAll(SetArgReferee<0>(result), Return(success)));
    }

    auto expect_steps(bounds_t coordinates = whole, bounds_t result = second) -> void
    {
        expect_first_step(true, coordinates);
        expect_second_step(true, coordinates, result);
    }

    auto expect_alignment(aligned_bounds_t aligned, bool success = true, bounds_t accumulator = second) -> void
    {
        EXPECT_CALL(mock_propagator, try_align(accumulator, -1, Eq(aligned_bounds_t{})))
            .WillOnce(DoAll(SetArgReferee<2>(aligned), Return(success)));
    }

    auto expect_weight(bounds_t accumulator, bounds_t coordinates, aligned_bounds_t weighted, bool success = true)
        -> void
    {
        EXPECT_CALL(mock_propagator, try_weight(accumulator, -1, coordinates, Eq(aligned_bounds_t{})))
            .WillOnce(DoAll(SetArgReferee<3>(weighted), Return(success)));
    }

    // weights the upper then the lower accumulator bound at one coordinate of a quotient piece
    auto expect_point(bounds_t accumulator, int64_t u, int128_t upper, int128_t lower) -> void
    {
        expect_weight({accumulator.upper, accumulator.upper}, {u, u}, {upper, upper});
        expect_weight({accumulator.lower, accumulator.lower}, {u, u}, {lower, lower});
    }

    // encloses and weights the whole nonzero-origin interval
    auto expect_whole_numerator(aligned_bounds_t weighted = {-500, 600}, bounds_t coordinates = whole) -> void
    {
        expect_steps(coordinates);
        expect_weight(second, coordinates, weighted);
    }
};

//
// preconditions and Horner steps
//

TEST_F(segment_validator_test_t, rejects_negative_width)
{
    EXPECT_EQ(sut.classify(unpacked, x_t::literal(-1), x_t{}), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_negative_origin)
{
    EXPECT_EQ(sut.classify(unpacked, width, x_t::literal(-1)), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_unrepresentable_endpoint)
{
    EXPECT_EQ(sut.classify(unpacked, width, max<x_t>()), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_failed_first_step)
{
    expect_first_step(false);
    EXPECT_EQ(sut.classify(unpacked, width, x_t{}), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_failed_second_step)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(false);
    EXPECT_EQ(sut.classify(unpacked, width, x_t{}), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_failed_nonzero_origin_step)
{
    InSequence sequence;
    expect_first_step(true);
    expect_second_step(false);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::unsafe);
}

//
// origin gain
//

TEST_F(segment_validator_test_t, rejects_failed_origin_alignment)
{
    InSequence sequence;
    expect_steps();
    expect_alignment({}, false);
    EXPECT_EQ(sut.classify(unpacked, width, x_t{}), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, accepts_aligned_origin_segment_without_weighting)
{
    InSequence sequence;
    expect_steps();
    expect_alignment({-22, 26});
    EXPECT_EQ(sut.classify(unpacked, width, x_t{}), segment_validation_t::valid);
}

TEST_F(segment_validator_test_t, accepts_origin_gain_at_both_output_limits)
{
    InSequence sequence;
    expect_steps();
    expect_alignment({min<int64_t>(), max<int64_t>()});
    EXPECT_EQ(sut.classify(unpacked, width, x_t{}), segment_validation_t::valid);
}

//
// nonzero-origin arithmetic
//

TEST_F(segment_validator_test_t, rejects_failed_weighting)
{
    InSequence sequence;
    expect_steps();
    expect_weight(second, whole, {}, false);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::unsafe);
}

struct numerator_overflow_case_t
{
    segment_validator_test_t::aligned_bounds_t weighted;
    int64_t g0;
};

struct numerator_overflow_test_t : segment_validator_test_t, WithParamInterface<numerator_overflow_case_t>
{};

numerator_overflow_case_t const numerator_overflow_cases[] = {
    {{0, max<int128_t>() - 15 * 17 + 1}, 15},
    {{min<int128_t>() + 15 * 17 - 1, 0}, -15},
};

TEST_P(numerator_overflow_test_t, rejects_anchor_plus_weighted_outside_wide_range)
{
    InSequence sequence;
    expect_steps();
    expect_weight(second, whole, GetParam().weighted);
    auto segment = unpacked;
    segment.g0 = y_t::literal(GetParam().g0);
    EXPECT_EQ(sut.classify(segment, width, origin), segment_validation_t::unsafe);
}

INSTANTIATE_TEST_SUITE_P(cases, numerator_overflow_test_t, ValuesIn(numerator_overflow_cases));

TEST_F(segment_validator_test_t, accepts_anchor_plus_weighted_at_wide_limits)
{
    InSequence sequence;
    expect_whole_numerator({0, max<int128_t>() - anchor});
    expect_point(second, 0, 0, 0);
    expect_point(second, 23, 300, -250);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::valid);
}

TEST_F(segment_validator_test_t, rejects_failed_endpoint_weighting)
{
    InSequence sequence;
    expect_whole_numerator();
    expect_weight({13, 13}, {0, 0}, {}, false);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::unsafe);
}

TEST_F(segment_validator_test_t, rejects_endpoint_numerator_outside_wide_range)
{
    InSequence sequence;
    expect_whole_numerator();
    expect_point(second, 0, max<int128_t>() - anchor + 1, 0);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::unsafe);
}

//
// nonzero-origin quotient over the whole interval
//

TEST_F(segment_validator_test_t, accepts_quotient_bounded_over_whole_interval)
{
    InSequence sequence;
    expect_whole_numerator();
    expect_point(second, 0, 0, 0);
    expect_point(second, 23, 300, -250);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::valid);
}

TEST_F(segment_validator_test_t, accepts_quotient_at_upper_and_lower_headroom_limits)
{
    InSequence sequence;
    expect_whole_numerator({min<int128_t>() / 2, max<int128_t>() / 2});
    expect_point(second, 0, upper_limit * 17 - anchor, lower_limit * 17 - anchor);
    expect_point(second, 23, upper_limit * 40 - anchor, lower_limit * 40 - anchor);
    EXPECT_EQ(sut.classify(unpacked, width, origin), segment_validation_t::valid);
}

struct quotient_limit_case_t
{
    int128_t upper;
    int128_t lower;
};

// one numerator unit past either headroom limit at the closing endpoint
struct quotient_limit_test_t : segment_validator_test_t, WithParamInterface<quotient_limit_case_t>
{
    // narrow widths retry each coordinate, so use a width with enough coordinates to retry pieces
    static constexpr auto wide = x_t::literal(64);
    static constexpr auto wide_whole = bounds_t{0, 64};
};

quotient_limit_case_t const quotient_limit_cases[] = {
    {segment_validator_test_t::upper_limit * 81 - segment_validator_test_t::anchor + 1, 0},
    {0, segment_validator_test_t::lower_limit * 81 - segment_validator_test_t::anchor - 1},
};

TEST_P(quotient_limit_test_t, retries_pieces_one_unit_past_headroom_limit)
{
    InSequence sequence;
    expect_whole_numerator({min<int128_t>() / 2, max<int128_t>() / 2}, wide_whole);
    expect_point(second, 0, 0, 0);
    expect_point(second, 64, GetParam().upper, GetParam().lower);
    expect_first_step(false, {0, 2});
    EXPECT_EQ(sut.classify(unpacked, wide, origin), segment_validation_t::unsafe);
}

INSTANTIATE_TEST_SUITE_P(cases, quotient_limit_test_t, ValuesIn(quotient_limit_cases));

TEST_F(segment_validator_test_t, validates_the_unpacked_segment)
{
    InSequence sequence;
    EXPECT_CALL(mock_segment, unpacked_segment()).WillOnce(Return(unpacked));
    expect_steps();
    expect_alignment({-22, 26});
    EXPECT_TRUE(sut(mock_segment, width, x_t{}));
}

//
// narrow intervals retry each coordinate exactly after the whole interval fails
//

struct segment_validator_point_test_t : segment_validator_test_t
{
    static constexpr auto narrow = x_t::literal(1);
    static constexpr auto narrow_whole = bounds_t{0, 1};
    static constexpr auto exact = bounds_t{4, 4};
    static constexpr auto too_high = upper_limit * 18 - anchor + 1;

    auto expect_whole_range_unproved() -> void
    {
        expect_whole_numerator({-500, max<int128_t>() / 2}, narrow_whole);
        expect_point(second, 0, 0, 0);
        expect_point(second, 1, too_high, 0);
    }
};

TEST_F(segment_validator_point_test_t, accepts_when_every_exact_coordinate_fits)
{
    InSequence sequence;
    expect_whole_range_unproved();
    expect_steps({0, 0}, exact);
    expect_point(exact, 0, 0, 0);
    expect_point(exact, 0, 0, 0);
    expect_steps({1, 1}, exact);
    expect_point(exact, 1, too_high - 1, 0);
    expect_point(exact, 1, too_high - 1, 0);
    EXPECT_EQ(sut.classify(unpacked, narrow, origin), segment_validation_t::valid);
}

TEST_F(segment_validator_point_test_t, reports_unproved_range_above)
{
    InSequence sequence;
    expect_whole_range_unproved();
    expect_steps({0, 0}, exact);
    expect_point(exact, 0, 0, 0);
    expect_point(exact, 0, 0, 0);
    expect_steps({1, 1}, exact);
    expect_point(exact, 1, too_high, 0);
    EXPECT_EQ(sut.classify(unpacked, narrow, origin), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_point_test_t, reports_unproved_range_below)
{
    InSequence sequence;
    expect_whole_range_unproved();
    expect_steps({0, 0}, exact);
    expect_point(exact, 0, 0, lower_limit * 17 - anchor - 1);
    EXPECT_EQ(sut.classify(unpacked, narrow, origin), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_point_test_t, reports_piece_propagation_failure_as_unsafe)
{
    InSequence sequence;
    expect_whole_range_unproved();
    expect_first_step(true, {0, 0});
    expect_second_step(false, {0, 0});
    EXPECT_EQ(sut.classify(unpacked, narrow, origin), segment_validation_t::unsafe);
}

TEST_F(segment_validator_point_test_t, rejects_through_boolean_interface)
{
    InSequence sequence;
    expect_whole_range_unproved();
    expect_steps({0, 0}, exact);
    expect_point(exact, 0, 0, 0);
    expect_point(exact, 0, 0, 0);
    expect_steps({1, 1}, exact);
    expect_point(exact, 1, too_high, 0);
    EXPECT_FALSE(sut(unpacked, narrow, origin));
}

// At the origin, narrow intervals retry each coordinate exactly after the whole interval fails to prove the range.
struct segment_validator_origin_point_test_t : segment_validator_point_test_t
{
    static constexpr auto beyond_upper = aligned_bounds_t{0, int128_t{max<int64_t>()} + 1};
    static constexpr auto beyond_lower = aligned_bounds_t{int128_t{min<int64_t>()} - 1, 0};

    auto expect_origin_point(int64_t u, aligned_bounds_t aligned) -> void
    {
        expect_steps({u, u}, exact);
        expect_alignment(aligned, true, exact);
    }
};

TEST_F(segment_validator_origin_point_test_t, accepts_when_every_exact_coordinate_fits)
{
    InSequence sequence;
    expect_steps(narrow_whole);
    expect_alignment(beyond_upper);
    expect_origin_point(0, {5, 5});
    expect_origin_point(1, {max<int64_t>(), max<int64_t>()});
    EXPECT_EQ(sut.classify(unpacked, narrow, x_t{}), segment_validation_t::valid);
}

TEST_F(segment_validator_origin_point_test_t, reports_unproved_range_above)
{
    InSequence sequence;
    expect_steps(narrow_whole);
    expect_alignment(beyond_upper);
    expect_origin_point(0, {5, 5});
    expect_origin_point(1, {int128_t{max<int64_t>()} + 1, int128_t{max<int64_t>()} + 1});
    EXPECT_EQ(sut.classify(unpacked, narrow, x_t{}), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_origin_point_test_t, reports_unproved_range_below)
{
    InSequence sequence;
    expect_steps(narrow_whole);
    expect_alignment(beyond_lower);
    expect_origin_point(0, {int128_t{min<int64_t>()} - 1, int128_t{min<int64_t>()} - 1});
    EXPECT_EQ(sut.classify(unpacked, narrow, x_t{}), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_origin_point_test_t, reports_piece_alignment_failure_as_unsafe)
{
    InSequence sequence;
    expect_steps(narrow_whole);
    expect_alignment(beyond_upper);
    expect_steps({0, 0}, exact);
    expect_alignment({}, false, exact);
    EXPECT_EQ(sut.classify(unpacked, narrow, x_t{}), segment_validation_t::unsafe);
}

//
// wider intervals retry 32 contiguous pieces of width >> 5, the last absorbing the remainder: 100 gives pieces of 3,
// with the last spanning [93, 100]
//

struct segment_validator_piece_test_t : segment_validator_test_t
{
    static constexpr auto wide = x_t::literal(100);
    static constexpr auto wide_whole = bounds_t{0, 100};
    static constexpr auto piece_accumulator = bounds_t{4, 6};
    static constexpr auto piece_count = int_t{32};

    static constexpr auto piece(int_t k) noexcept -> bounds_t
    {
        return {3 * k, k + 1 == piece_count ? 100 : 3 * k + 3};
    }

    auto expect_origin_piece(int_t k, aligned_bounds_t aligned) -> void
    {
        expect_steps(piece(k), piece_accumulator);
        expect_alignment(aligned, true, piece_accumulator);
    }

    auto expect_quotient_piece(int_t k, int128_t upper_at_right) -> void
    {
        expect_steps(piece(k), piece_accumulator);
        expect_point(piece_accumulator, piece(k).lower, 0, 0);
        expect_point(piece_accumulator, piece(k).upper, upper_at_right, 0);
    }

    auto expect_whole_quotient_unproved() -> void
    {
        expect_whole_numerator({-500, max<int128_t>() / 2}, wide_whole);
        expect_point(second, 0, 0, 0);
        expect_point(second, 100, upper_limit * 117 - anchor + 1, 0);
    }
};

TEST_F(segment_validator_piece_test_t, proves_origin_gain_over_every_piece)
{
    InSequence sequence;
    expect_steps(wide_whole);
    expect_alignment({0, int128_t{max<int64_t>()} + 1});
    for (auto k = int_t{0}; k < piece_count; ++k) expect_origin_piece(k, {0, max<int64_t>()});
    EXPECT_EQ(sut.classify(unpacked, wide, x_t{}), segment_validation_t::valid);
}

TEST_F(segment_validator_piece_test_t, stops_origin_pieces_at_first_unproved_range)
{
    InSequence sequence;
    expect_steps(wide_whole);
    expect_alignment({0, int128_t{max<int64_t>()} + 1});
    for (auto k = int_t{0}; k < 5; ++k) expect_origin_piece(k, {0, max<int64_t>()});
    expect_origin_piece(5, {0, int128_t{max<int64_t>()} + 1});
    EXPECT_EQ(sut.classify(unpacked, wide, x_t{}), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_piece_test_t, proves_quotient_over_every_piece)
{
    InSequence sequence;
    expect_whole_quotient_unproved();
    for (auto k = int_t{0}; k < piece_count; ++k)
    {
        auto const x = int128_t{origin.value} + piece(k).upper;
        expect_quotient_piece(k, upper_limit * x - anchor);
    }
    EXPECT_EQ(sut.classify(unpacked, wide, origin), segment_validation_t::valid);
}

TEST_F(segment_validator_piece_test_t, stops_quotient_pieces_at_first_unproved_range)
{
    InSequence sequence;
    expect_whole_quotient_unproved();
    expect_quotient_piece(0, 0);
    expect_quotient_piece(1, upper_limit * (17 + 6) - anchor + 1);
    EXPECT_EQ(sut.classify(unpacked, wide, origin), segment_validation_t::range_unproved);
}

TEST_F(segment_validator_piece_test_t, stops_quotient_pieces_at_first_propagation_failure)
{
    InSequence sequence;
    expect_whole_quotient_unproved();
    expect_quotient_piece(0, 0);
    expect_first_step(true, piece(1));
    expect_second_step(false, piece(1));
    EXPECT_EQ(sut.classify(unpacked, wide, origin), segment_validation_t::unsafe);
}

} // namespace
} // namespace crv::spline
