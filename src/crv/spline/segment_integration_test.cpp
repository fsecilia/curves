// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/polynomial.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <vector>

namespace crv::spline {
namespace {

namespace segment_safety_tests {

using x_t = fixed_t<int64_t, 0>;
using y_t = fixed_t<int64_t, 0>;
using traits_t = spline::traits_t<spline::unpacked_field_t<int64_t>, y_t>;
using unpacked_segment_t = traits_t::unpacked_segment_t;
using bounds_shifter_t = shifter_t<rounding_modes::shr::fast::nearest_up>;
using bounds_propagator_t = horner_bounds_propagator_t<int64_t, bounds_shifter_t>;
using validator_t = segment_validator_t<traits_t, x_t, y_t, bounds_propagator_t>;
constexpr auto sut = validator_t{.propagate = {.shifter = bounds_shifter_t{}}};
constexpr auto narrow_min = min<int64_t>();
constexpr auto narrow_max = max<int64_t>();

constexpr auto make_segment(int64_t d, int_t d_shift, int64_t c, int_t c_shift, int64_t b, int_t b_shift,
    int64_t g0 = 0) noexcept -> unpacked_segment_t
{
    return {
        .d = {.significand = d, .shift = d_shift},
        .c = {.significand = c, .shift = c_shift},
        .b = {.significand = b, .shift = b_shift},
        .g0 = y_t::literal(g0),
    };
}

// zero local coordinate still validates coefficient additions and final alignment
static_assert(sut(make_segment(narrow_max, 0, narrow_min, 0, 0, 0), x_t::literal(0), x_t{0}));

// signed minimum is handled as a value, not by taking an unrepresentable signed absolute value
static_assert(sut(make_segment(narrow_min, 0, 0, 0, 0, 0), x_t::literal(1), x_t{0}));

// largest positive product and widest right-shift bias fit the wide intermediate
static_assert(sut(make_segment(narrow_max, 127, 0, 127, 0, 0), x_t::literal(narrow_max), x_t{0}));

// stage narrowing boundary and one-past coefficient addition
static_assert(sut(make_segment(narrow_max, 0, 0, 0, 0, 0), x_t::literal(1), x_t{0}));
static_assert(!sut(make_segment(narrow_max, 0, 1, 0, 0, 0), x_t::literal(1), x_t{0}));

// first Horner stage can fit while the second overflows its mathematical accumulator
static_assert(!sut(make_segment(1, 0, narrow_max - 1, 0, 1, 0), x_t::literal(1), x_t{0}));

// mandatory subdivision can turn an unsafe quadratic envelope into a safe one
constexpr auto quadratic = make_segment(1, 0, 0, 0, 0, 0);
static_assert(!sut(quadratic, x_t::literal(3'037'000'500), x_t{0}));
static_assert(sut(quadratic, x_t::literal(1'518'500'250), x_t{0}));

// the origin gain is admitted only when representable: both signs at the boundary, one past it, a value that fits
// only the wide alignment, and an alignment that overflows the wide type
static_assert(
    sut.classify(make_segment(0, 0, 0, 0, narrow_max, 0), x_t::literal(1), x_t{0}) == segment_validation_t::valid);
static_assert(sut.classify(make_segment(0, 0, 0, 0, -1, -63), x_t::literal(1), x_t{0}) == segment_validation_t::valid);
static_assert(
    sut.classify(make_segment(0, 0, 0, 0, 1, -63), x_t::literal(1), x_t{0}) == segment_validation_t::range_unproved);
static_assert(sut(make_segment(0, 0, 0, 0, -1, -1), x_t::literal(1), x_t{0}));
static_assert(
    sut.classify(make_segment(0, 0, 0, 0, -1, -127), x_t::literal(1), x_t{0}) == segment_validation_t::range_unproved);
static_assert(
    sut.classify(make_segment(0, 0, 0, 0, narrow_max, -127), x_t::literal(1), x_t{0}) == segment_validation_t::unsafe);

// An overshooting first segment with representable endpoint gains: H(u) = (2K - u)*u peaks at K^2 inside [0, 2K]
// and is zero at both ends. The whole-interval enclosure bounds H by 2K*2K = 4K^2.
constexpr auto overshoot(int64_t k, int_t left_shift) noexcept -> unpacked_segment_t
{
    return make_segment(-1, 0, 2 * k, 0, 0, -left_shift);
}
constexpr auto overshoot_k = int64_t{1} << 30;
constexpr auto overshoot_k_nonzero = int64_t{1} << 20;
constexpr auto overshoot_width = x_t::literal(2 * overshoot_k);
// peak 2^62 fits; the whole interval cannot prove it, its 32 pieces can
static_assert(sut.classify(overshoot(overshoot_k, 2), overshoot_width, x_t{0}) == segment_validation_t::valid);
// peak 2^63 does not fit
static_assert(sut.classify(overshoot(overshoot_k, 3), overshoot_width, x_t{0}) == segment_validation_t::range_unproved);
// peak (2^30 - 2^20)^2 * 8 < 2^63 fits, but each piece's enclosure still exceeds y_t: a conservative rejection
constexpr auto near_k = overshoot_k - (int64_t{1} << 20);
static_assert(
    sut.classify(overshoot(near_k, 3), x_t::literal(2 * near_k), x_t{0}) == segment_validation_t::range_unproved);

// An overshooting segment at a nonzero origin: with x0 = 2K and the same H(u) = (2K - u)*u, the gain
// H(u)*u*2^L/(x0 + u) peaks near 0.18*2^63 for L = 22 and is zero at u = 2K. The whole interval's quotient bound
// evaluates H's enclosure bound 4K^2 at u = 2K, reaching 2^63, so only the 32 pieces prove it. With L = 25 the true
// peak exceeds y_t.
constexpr auto nonzero_overshoot(int_t left_shift) noexcept -> unpacked_segment_t
{
    return make_segment(-1, 0, 2 * overshoot_k_nonzero, 0, 0, -left_shift);
}
static_assert(
    sut.classify(nonzero_overshoot(22), x_t::literal(2 * overshoot_k_nonzero), x_t::literal(2 * overshoot_k_nonzero))
    == segment_validation_t::valid);
static_assert(
    sut.classify(nonzero_overshoot(25), x_t::literal(2 * overshoot_k_nonzero), x_t::literal(2 * overshoot_k_nonzero))
    == segment_validation_t::range_unproved);

// dynamic shift extrema are accepted when arithmetic permits them and rejected when the count is invalid
static_assert(sut(make_segment(0, 127, 0, 127, 0, -127), x_t::literal(1), x_t{0}));
static_assert(!sut(make_segment(0, 128, 0, 0, 0, 0), x_t::literal(1), x_t{0}));
static_assert(!sut(make_segment(0, 0, 0, 0, 0, 128), x_t::literal(1), x_t{0}));

// A nonzero-origin gain must keep two output units of headroom, even at its exact anchor: the margin is a sufficient
// condition, not the exact representable set. The origin segment has no quotient and needs no headroom.
static_assert(sut(make_segment(0, 0, 0, 0, narrow_min, 0, narrow_max), x_t::literal(1), x_t{0}));
static_assert(sut(make_segment(0, 0, 0, 0, narrow_min, 0, narrow_max - 2), x_t::literal(1), x_t{1}));
static_assert(sut.classify(make_segment(0, 0, 0, 0, narrow_min, 0, narrow_max - 1), x_t::literal(1), x_t{1})
    == segment_validation_t::range_unproved);
static_assert(sut(make_segment(0, 0, 0, 0, narrow_max, 0, narrow_min + 2), x_t::literal(1), x_t{1}));
static_assert(sut.classify(make_segment(0, 0, 0, 0, narrow_max, 0, narrow_min + 1), x_t::literal(1), x_t{1})
    == segment_validation_t::range_unproved);

// a secant far outside y_t is safe at a nonzero origin when its weighted gain stays inside y_t
static_assert(sut(make_segment(0, 0, 0, 0, 1, -100, 0), x_t::literal(1), x_t::literal(int64_t{1} << 40)));
static_assert(!sut(make_segment(0, 0, 0, 0, 1, -100, 0), x_t::literal(1), x_t::literal(int64_t{1} << 30)));

// interval endpoint itself must be representable
static_assert(!sut(make_segment(0, 0, 0, 0, 0, 0), x_t::literal(1), x_t::literal(narrow_max)));

} // namespace segment_safety_tests

namespace segment_tests {

using x_t = fixed_t<int64_t, 14>;
using y_t = fixed_t<int64_t, 18>;
using traits_t = traits_t<spline::unpacked_field_t<int64_t>, y_t>;
using packed_segment_t = traits_t::packed_segment_t;
using unpacked_segment_t = traits_t::unpacked_segment_t;
using packed_field_t = traits_t::packed_field_t;
using unpacked_field_t = traits_t::unpacked_field_t;
using field_layout_t = spline::field_layout_t<packed_field_t>;
using segment_layout_t = spline::segment_layout_t<field_layout_t>;
constexpr auto segment_layout = segment_layout_t{
    .intermediate = {.shift_width = 4, .is_signed = false},
    .final = {.shift_width = 4, .is_signed = true},
};
using field_unpacker_t = spline::field_unpacker_t<traits_t::unpacked_field_t>;
using segment_unpacker_t = segment_unpacker_t<packed_segment_t, unpacked_segment_t, field_unpacker_t, segment_layout>;
using segment_evaluator_t = segment_evaluator_t<traits_t, x_t, y_t>;
using sut_t = segment_t<traits_t, x_t, segment_unpacker_t, segment_evaluator_t>;

constexpr auto pack_field = spline::field_packer_t<packed_field_t>{};
constexpr auto packed_segment = packed_segment_t{
    .d = pack_field(unpacked_field_t{.significand = 0, .shift = 0}, segment_layout.intermediate),
    .c = pack_field(unpacked_field_t{.significand = 0, .shift = 0}, segment_layout.intermediate),
    .b = pack_field(unpacked_field_t{.significand = 7, .shift = 0}, segment_layout.final),
    .g0 = y_t::literal(11),
};
constexpr auto sut = sut_t{packed_segment};
constexpr auto unpacked_segment = unpacked_segment_t{
    .d = {.significand = 0, .shift = 0},
    .c = {.significand = 0, .shift = 0},
    .b = {.significand = 7, .shift = 0},
    .g0 = y_t::literal(11),
};

static_assert(sizeof(sut_t) == 32);
static_assert(std::is_trivially_copyable_v<sut_t>);
static_assert(std::is_standard_layout_v<sut_t>);
static_assert(sut.unpacked_segment() == unpacked_segment);
static_assert(sut == sut_t{packed_segment});
static_assert(sut != sut_t{});
static_assert(sut(x_t::literal(2), x_t::literal(2)) == y_t::literal(11));
using bounds_shifter_t = shifter_t<rounding_modes::shr::fast::nearest_up>;
using bounds_propagator_t = horner_bounds_propagator_t<int64_t, bounds_shifter_t>;
using validator_t = segment_validator_t<traits_t, x_t, y_t, bounds_propagator_t>;
static_assert(validator_t{.propagate = {.shifter = bounds_shifter_t{}}}(sut, x_t::literal(4), x_t::literal(2)));

} // namespace segment_tests

struct spline_induced_gain_segment_test_t : Test
{
    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using cubic_t = policy_t::cubic_t;
    using segment_t = policy_t::segment_t;
    using segment_factory_t = policy_t::segment_factory_t;

    segment_factory_t make_segment = spline_generator_factory_t<policy_t>{}.create_segment_factory();

    auto test(cubic_t const& transfer, x_t x0, x_t width, std::vector<x_t> const& offsets, scalar_t tolerance = 3e-10)
        -> void
    {
        ASSERT_GE(x0, x_t{0});
        ASSERT_GT(width, x_t{0});
        auto const result = make_segment(transfer, transfer[2], width, x0);
        ASSERT_TRUE(result);
        auto const& segment = *result;

        for (auto const u : offsets)
        {
            ASSERT_GE(u, x_t{0});
            ASSERT_LE(u, width);
            auto const x = x_t::literal(x0.value + u.value);
            auto const x_real = from_fixed<scalar_t>(x);
            auto const u_real = from_fixed<scalar_t>(u);
            auto const expected = x == x_t{0} ? transfer[2] : transfer(u_real) / x_real;
            auto const actual = from_fixed<scalar_t>(segment(x, x0));

            EXPECT_NEAR(actual, expected, tolerance * std::max(std::abs(expected), scalar_t{1}))
                << "x0=" << from_fixed<scalar_t>(x0) << ", u=" << u_real << ", x=" << x_real;
        }
    }
};

static_assert(sizeof(typename spline_induced_gain_segment_test_t::segment_t) == 32);
static_assert(std::is_trivially_copyable_v<typename spline_induced_gain_segment_test_t::segment_t>);

struct spline_wide_secant_segment_test_t : Test
{
    using policy_t = default_spline_policy_t<float_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using unpacked_segment_t = policy_t::unpacked_segment_t;
    using segment_t = policy_t::segment_t;
    using validator_t = policy_t::segment_validator_t;
    using packer_t = policy_t::segment_packer_t;

    static constexpr auto validate = validator_t{.propagate = {.shifter = policy_t::bounds_shifter_t{}}};
    static constexpr auto pack = packer_t{.pack_field = policy_t::field_packer_t{}};
    static constexpr auto width = x_t::literal(256);
    static constexpr auto origin = width;
    static constexpr auto endpoint = x_t::literal(512);
};

TEST_F(spline_wide_secant_segment_test_t, evaluates_secant_beyond_output_range_without_saturating)
{
    // S = 2^63 raw does not fit y_t, but (g0*x0 + S*u)/x = (-256 + 2^71)/512 rounds to 2^62. Saturating S first
    // would have produced 2^62 - 1.
    constexpr auto fields = unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = 1, .shift = -63},
        .g0 = y_t::literal(-1),
    };
    constexpr auto segment = segment_t{pack(fields)};
    static_assert(segment.unpacked_segment() == fields);
    static_assert(validate(segment, width, origin));
    EXPECT_EQ(segment(origin, origin), fields.g0);
    EXPECT_EQ(segment(endpoint, origin), y_t::literal(int64_t{1} << 62));
}

TEST_F(spline_wide_secant_segment_test_t, rejects_gain_beyond_output_range_instead_of_saturating)
{
    // The right endpoint reaches the signed accumulator minimum, so the weighted secant is about -2^135 raw and the
    // gain about -2^126 raw. The old evaluator saturated S and returned -2^62.
    constexpr auto fields = unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = -(int64_t{1} << 55) + 1, .shift = 0},
        .b = {.significand = -256, .shift = -64},
        .g0 = y_t::literal(-1),
    };
    constexpr auto segment = segment_t{pack(fields)};
    static_assert(segment.unpacked_segment() == fields);
    static_assert(!validate(segment, width, origin));
}

TEST_F(spline_wide_secant_segment_test_t, rejects_unrepresentable_weighted_secant_at_widened_shift)
{
    // The unpacked validator admits a wider shift range than the production packed layout. A left shift of 127 of
    // the weighted accumulator overflows the wide intermediate.
    constexpr auto fields = unpacked_segment_t{
        .d = {.significand = 0, .shift = 0},
        .c = {.significand = 0, .shift = 0},
        .b = {.significand = -1, .shift = -127},
        .g0 = y_t::literal(0),
    };
    static_assert(!validate(fields, width, origin));
}

TEST_F(spline_induced_gain_segment_test_t, first_segment_is_continuous_at_zero_without_division)
{
    // T(u)=0.75u + 0.5u^2 - 0.125u^3, so G(0)=T'(0)=0.75.
    auto const transfer = cubic_t{-0.125, 0.5, 0.75, 0.0};
    auto const width = to_fixed<x_t>(0.3);
    test(transfer, x_t{0}, width,
        {x_t{0}, x_t::literal(1), x_t::literal(width.value / 3), x_t::literal(width.value - 1), width});
}

TEST_F(spline_induced_gain_segment_test_t, agrees_with_transfer_quotient_on_arbitrary_non_dyadic_interval)
{
    auto const transfer = cubic_t{0.03125, -0.125, 1.25, 3.75};
    auto const x0 = to_fixed<x_t>(7.123456789);
    auto const width = to_fixed<x_t>(0.300000001);
    test(transfer, x0, width,
        {x_t{0}, x_t::literal(1), x_t::literal(width.value / 2), x_t::literal(width.value - 1), width});
}

TEST_F(spline_induced_gain_segment_test_t, agrees_with_transfer_quotient_for_odd_raw_origin_and_width)
{
    auto const x0 = x_t::literal(123456789);
    auto const width = x_t::literal(12345);
    auto const transfer = cubic_t{-0.25, 0.125, 2.0, from_fixed<scalar_t>(x0) * 1.75};
    test(transfer, x0, width, {x_t{0}, x_t::literal(1), x_t::literal(6172), x_t::literal(12344), width});
}

TEST_F(spline_induced_gain_segment_test_t, agrees_near_minimum_refinement_width_and_on_large_width)
{
    auto const small_width = to_fixed<x_t>(std::ldexp(1.0, policy_t::log2_min_width));
    auto const small_x0 = x_t::literal(small_width.value * 3 + 7);
    auto const small_transfer = cubic_t{0.5, -0.25, 1.125, from_fixed<scalar_t>(small_x0) * 1.125};
    test(small_transfer, small_x0, small_width,
        {x_t{0}, x_t::literal(1), x_t::literal(small_width.value / 2), x_t::literal(small_width.value - 1),
            small_width});

    auto const large_x0 = x_t{17};
    auto const large_width = x_t{200};
    auto const large_transfer = cubic_t{1e-7, -2e-4, 1.5, 34.0};
    test(large_transfer, large_x0, large_width,
        {x_t{0}, x_t::literal(1), large_width / 2, x_t::literal(large_width.value - 1), large_width}, 2e-9);
}

TEST_F(spline_induced_gain_segment_test_t, rejects_first_clear_unrepresentable_gain_anchor)
{
    auto const result = make_segment(cubic_t{0.0, 0.0, 0.0, 1024.0}, 0.0, x_t{1}, x_t{1});

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().reason, spline_construction_error_reason_t::gain_anchor_not_representable);
    EXPECT_EQ(result.error().left, x_t{1});
    EXPECT_EQ(result.error().right, x_t{2});
}

TEST_F(spline_induced_gain_segment_test_t, handles_small_and_large_g0_minus_s_without_a_second_approximation)
{
    auto const width = to_fixed<x_t>(0.75);
    auto const x0 = x_t{2};

    // g0=a/x0=2, close to S near the left endpoint.
    test(cubic_t{1e-4, -2e-4, 2.0001, 4.0}, x0, width, {x_t{0}, x_t::literal(1), width / 2, width});

    // g0=20 while S starts near one, exercising a much larger correction.
    test(cubic_t{-0.01, 0.05, 1.0, 40.0}, x0, width, {x_t{0}, x_t::literal(1), width / 2, width});
}

} // namespace
} // namespace crv::spline
