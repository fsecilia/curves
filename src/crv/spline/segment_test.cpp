// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "segment.hpp"
#include <crv/spline/construction/segment/field_packer.hpp>
#include <crv/spline/construction/segment/segment_packer.hpp>
#include <crv/test/test.hpp>
#include <type_traits>

namespace crv::spline {
namespace {

using layout_y_t = fixed_t<int64_t, 20>;
using layout_traits_t = spline::traits_t<spline::unpacked_field_t<int_t>, layout_y_t>;
using packed_field_t = layout_traits_t::packed_field_t;
using unpacked_field_t = layout_traits_t::unpacked_field_t;
using significand_t = layout_traits_t::significand_t;
using packed_segment_t = layout_traits_t::packed_segment_t;
using unpacked_segment_t = layout_traits_t::unpacked_segment_t;
using field_layout_t = spline::field_layout_t<packed_field_t>;
using field_packer_t = spline::field_packer_t<packed_field_t>;
using field_unpacker_t = spline::field_unpacker_t<unpacked_field_t>;
using segment_layout_t = spline::segment_layout_t<field_layout_t>;

namespace field_layout_tests {

static_assert(field_layout_t{0, false}.shift_mask() == 0x0ULL);
static_assert(field_layout_t{8, false}.shift_mask() == 0xffULL);

constexpr auto signed_seven_bit = field_layout_t{7, true};
static_assert(signed_seven_bit.min_shift() == -64);
static_assert(signed_seven_bit.max_shift() == 63);
static_assert(signed_seven_bit.min_exponent() == -63);
static_assert(signed_seven_bit.max_exponent() == 64);

constexpr auto signed_four_bit = field_layout_t{4, true};
static_assert(signed_four_bit.min_shift() == -8);
static_assert(signed_four_bit.max_shift() == 7);
static_assert(signed_four_bit.min_exponent() == -7);
static_assert(signed_four_bit.max_exponent() == 8);

constexpr auto unsigned_four_bit = field_layout_t{4, false};
static_assert(unsigned_four_bit.min_shift() == 0);
static_assert(unsigned_four_bit.max_shift() == 15);
static_assert(unsigned_four_bit.min_exponent() == -15);
static_assert(unsigned_four_bit.max_exponent() == 0);

using small_packed_field_t = uint8_t;
using small_unpacked_field_t = spline::unpacked_field_t<int8_t>;
using small_field_layout_t = spline::field_layout_t<small_packed_field_t>;

constexpr auto small_signed_four_bit = small_field_layout_t{4, true};
static_assert(small_signed_four_bit.min_significand() == -8);
static_assert(small_signed_four_bit.max_significand() == 7);
static_assert(small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = -8, .shift = 0}));
static_assert(small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 7, .shift = 0}));
static_assert(!small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = -9, .shift = 0}));
static_assert(!small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 8, .shift = 0}));
static_assert(small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 0, .shift = -8}));
static_assert(small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 0, .shift = 7}));
static_assert(!small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 0, .shift = -9}));
static_assert(!small_signed_four_bit.is_encodable(small_unpacked_field_t{.significand = 0, .shift = 8}));

} // namespace field_layout_tests

namespace field_unpacker_tests {

constexpr auto test_unpack(unpacked_field_t unpacked_field, field_layout_t field_layout) noexcept -> bool
{
    auto const packed = field_packer_t{}(unpacked_field, field_layout);
    return field_unpacker_t{}(packed, field_layout) == unpacked_field;
}

static_assert(test_unpack({.significand = 5, .shift = 3}, {.shift_width = 4, .is_signed = false}));
static_assert(test_unpack({.significand = -5, .shift = -3}, {.shift_width = 4, .is_signed = true}));

} // namespace field_unpacker_tests

namespace segment_unpacker_tests {

constexpr auto intermediate_shift_width = 5;
constexpr auto final_shift_width = 9;
constexpr auto segment_layout = segment_layout_t{
    .intermediate = {.shift_width = intermediate_shift_width, .is_signed = false},
    .final = {.shift_width = final_shift_width, .is_signed = true},
};

struct echoing_field_unpacker_t
{
    using unpacked_field_t = spline::unpacked_field_t<int_t>;

    constexpr auto operator()(packed_field_t packed_field, field_layout_t layout) const noexcept -> unpacked_field_t
    {
        return {.significand = static_cast<significand_t>(packed_field), .shift = layout.shift_width};
    }
};

constexpr auto unpacker
    = segment_unpacker_t<packed_segment_t, unpacked_segment_t, echoing_field_unpacker_t, segment_layout>{};
constexpr auto g0 = layout_y_t::literal(40);
constexpr auto packed = packed_segment_t{.d = 10, .c = 20, .b = 30, .g0 = g0};

static_assert(unpacker(packed, 0) == unpacked_field_t{.significand = 10, .shift = intermediate_shift_width});
static_assert(unpacker(packed, 1) == unpacked_field_t{.significand = 20, .shift = intermediate_shift_width});
static_assert(unpacker(packed, 2) == unpacked_field_t{.significand = 30, .shift = final_shift_width});

constexpr auto unpacked = unpacker(packed);
static_assert(unpacked.d == unpacked_field_t{.significand = 10, .shift = intermediate_shift_width});
static_assert(unpacked.c == unpacked_field_t{.significand = 20, .shift = intermediate_shift_width});
static_assert(unpacked.b == unpacked_field_t{.significand = 30, .shift = final_shift_width});
static_assert(unpacked.g0 == g0);

constexpr auto packer = segment_packer_t<packed_segment_t, unpacked_segment_t, field_packer_t, segment_layout>{};
constexpr auto real_unpacker
    = segment_unpacker_t<packed_segment_t, unpacked_segment_t, field_unpacker_t, segment_layout>{};
constexpr auto roundtrip_source = unpacked_segment_t{
    .d = {.significand = 1234567, .shift = 17},
    .c = {.significand = -2345678, .shift = 9},
    .b = {.significand = 3456789, .shift = -37},
    .g0 = layout_y_t::literal(-4567890),
};
static_assert(real_unpacker(packer(roundtrip_source)) == roundtrip_source);

static_assert(sizeof(packed_segment_t) == 32);
static_assert(std::is_trivially_copyable_v<packed_segment_t>);

} // namespace segment_unpacker_tests

namespace segment_evaluator_tests {

// Deliberately different fixed formats. The numerator has y_frac+x_frac and division by x back to y has
// compile-time radix shift x_frac-(y_frac+x_frac)+y_frac == 0.
using x_t = fixed_t<int32_t, 7>;
using y_t = fixed_t<int64_t, 19>;
using traits_t = spline::traits_t<spline::unpacked_field_t<int64_t>, y_t>;
using unpacked_segment_t = traits_t::unpacked_segment_t;
constexpr auto evaluate = segment_evaluator_t<traits_t, x_t, y_t>{};
constexpr auto evaluate_truncating = segment_evaluator_t<traits_t, x_t, y_t, rounding_modes::shr::truncate>{};
static_assert(decltype(evaluate)::quotient_divide_shift == 0);

template <typename value_t> constexpr auto constant_s(value_t s_raw, value_t g0_raw) noexcept -> unpacked_segment_t
{
    return {
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = static_cast<int64_t>(s_raw), .shift = 0},
        .g0 = y_t::literal(static_cast<int64_t>(g0_raw)),
    };
}

// First segment: x==0 is valid and no division occurs.
static_assert(evaluate(constant_s(11, 99), x_t::literal(0), x_t::literal(0)) == y_t::literal(11));
static_assert(evaluate(constant_s(11, 99), x_t::literal(7), x_t::literal(0)) == y_t::literal(11));

constexpr auto rounded_s = unpacked_segment_t{
    .d = {.significand = 0, .shift = 0},
    .c = {.significand = 0, .shift = 0},
    .b = {.significand = 3, .shift = 1},
    .g0 = y_t{},
};
static_assert(evaluate_truncating(rounded_s, x_t{}, x_t{}) == y_t::literal(1));

// At a nonzero segment origin x==x0, the induced identity returns g0 exactly.
static_assert(evaluate(constant_s(10, 14), x_t::literal(3), x_t::literal(3)) == y_t::literal(14));

// Gain below, above, and equal to the anchor.
static_assert(evaluate(constant_s(10, 14), x_t::literal(6), x_t::literal(3)) == y_t::literal(12));
static_assert(evaluate(constant_s(14, 10), x_t::literal(6), x_t::literal(3)) == y_t::literal(12));
static_assert(evaluate(constant_s(12, 12), x_t::literal(6), x_t::literal(3)) == y_t::literal(12));

// x >> x0 weights the secant heavily.
static_assert(evaluate(constant_s(10, 110), x_t::literal(100), x_t::literal(1)) == y_t::literal(11));

// Explicit nearest-away division of the gain itself: exact gains 10.5, 9.5, and -9.5 round away from zero.
static_assert(evaluate(constant_s(10, 11), x_t::literal(2), x_t::literal(1)) == y_t::literal(11));
static_assert(evaluate(constant_s(10, 9), x_t::literal(2), x_t::literal(1)) == y_t::literal(10));
static_assert(evaluate(constant_s(-10, -9), x_t::literal(2), x_t::literal(1)) == y_t::literal(-10));

// The weighted product is shifted before division with nearest-up rounding: 3*1/2 = 1.5 becomes 2, then 2/2 = 1.
// -3*1/2 = -1.5 becomes -1, then -1/2 rounds away to -1.
constexpr auto halving_s = [](int64_t significand) constexpr noexcept {
    return unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = significand, .shift = 1},
        .g0 = y_t{},
    };
};
static_assert(evaluate(halving_s(3), x_t::literal(2), x_t::literal(1)) == y_t::literal(1));
static_assert(evaluate(halving_s(-3), x_t::literal(2), x_t::literal(1)) == y_t::literal(-1));

// A secant far beyond y_t still yields its representable weighted gain instead of saturating. S = 2^70 raw, g0 = 5,
// x0 = 2^20 and u = 1 give (5*2^20 + 2^70)/(2^20 + 1) = 1125898833101828.9..., which rounds to ...829.
constexpr auto wide_secant = unpacked_segment_t{
    .d = {.significand = 0, .shift = 0},
    .c = {.significand = 0, .shift = 0},
    .b = {.significand = 128, .shift = -63},
    .g0 = y_t::literal(5),
};
static_assert(evaluate(wide_secant, x_t::literal((1 << 20) + 1), x_t::literal(1 << 20))
    == y_t::literal(int64_t{1125898833101829}));
static_assert(evaluate(wide_secant, x_t::literal(1 << 20), x_t::literal(1 << 20)) == y_t::literal(5));

TEST(segment_evaluator_test, recovers_extreme_anchors_exactly)
{
    auto const x = x_t::literal(1);
    auto const max_y = max<typename y_t::value_t>();
    auto const min_y = min<typename y_t::value_t>();

    EXPECT_EQ(evaluate(constant_s(max_y, min_y), x, x), y_t::literal(min_y));
    EXPECT_EQ(evaluate(constant_s(min_y, max_y), x, x), y_t::literal(max_y));
}

} // namespace segment_evaluator_tests

} // namespace
} // namespace crv::spline
