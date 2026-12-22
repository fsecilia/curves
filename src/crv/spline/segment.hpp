// SPDX-License-Identifier: MIT

/// \file
/// \brief dynamically-packed fixed-point induced-gain spline segment
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/algorithm.hpp>
#include <crv/math/cmp.hpp>
#include <crv/math/division/divider.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/int_traits.hpp>
#include <crv/math/integer.hpp>
#include <crv/math/rounding_mode.hpp>
#include <crv/math/shifter.hpp>
#include <crv/spline/horner_bounds.hpp>
#include <cassert>
#include <climits>
#include <concepts>
#include <type_traits>

namespace crv::spline {

//
// traits
//

constexpr auto dynamic_fields_per_segment = 3;

template <typename t_unpacked_field_t, is_fixed t_y_t> struct unpacked_segment_t
{
    using unpacked_field_t = t_unpacked_field_t;
    using y_t = t_y_t;

    unpacked_field_t d;
    unpacked_field_t c;
    unpacked_field_t b;
    y_t g0;

    constexpr auto operator==(unpacked_segment_t const&) const noexcept -> bool = default;
};

template <typename t_packed_field_t, is_fixed t_y_t> struct packed_segment_t
{
    using packed_field_t = t_packed_field_t;
    using y_t = t_y_t;

    packed_field_t d;
    packed_field_t c;
    packed_field_t b;
    y_t g0;

    constexpr auto operator==(packed_segment_t const&) const noexcept -> bool = default;
};

template <typename t_unpacked_field_t, is_fixed t_y_t> struct traits_t
{
    using unpacked_field_t = t_unpacked_field_t;
    using significand_t = unpacked_field_t::significand_t;
    using y_t = t_y_t;

    using packed_field_t = make_unsigned_t<significand_t>; // [signed significand | unsigned shift]

    using packed_segment_t = crv::spline::packed_segment_t<packed_field_t, y_t>;
    using unpacked_segment_t = crv::spline::unpacked_segment_t<unpacked_field_t, y_t>;
};

//
// layouts
//

template <typename t_packed_field_t> struct field_layout_t
{
    using packed_field_t = t_packed_field_t;
    using packed_significand_t = make_signed_t<packed_field_t>;

    int_t shift_width;
    bool is_signed;

    constexpr auto shift_mask() const noexcept -> packed_field_t
    {
        return static_cast<packed_field_t>((packed_field_t{1} << shift_width) - 1);
    }

    /// returns the inclusive lower significand limit
    constexpr auto min_significand() const noexcept -> packed_significand_t
    {
        return static_cast<packed_significand_t>(min<packed_significand_t>() >> shift_width);
    }

    /// returns the inclusive upper significand limit
    constexpr auto max_significand() const noexcept -> packed_significand_t
    {
        return static_cast<packed_significand_t>(max<packed_significand_t>() >> shift_width);
    }

    /// checks whether an unpacked field can be encoded exactly in this layout
    template <typename unpacked_field_t>
    constexpr auto is_encodable(unpacked_field_t const& unpacked_field) const noexcept -> bool
    {
        return min_shift() <= unpacked_field.shift && unpacked_field.shift <= max_shift()
            && !cmp_less(unpacked_field.significand, min_significand())
            && !cmp_greater(unpacked_field.significand, max_significand());
    }

    constexpr auto min_shift() const noexcept -> int_t
    {
        if (!is_signed) return 0;
        return -max_shift() - 1;
    }

    constexpr auto max_shift() const noexcept -> int_t
    {
        if (!is_signed) return static_cast<int_t>(shift_mask());
        return static_cast<int_t>((packed_field_t{1} << shift_width) >> 1) - 1;
    }

    // a shift is a negated exponent, so asymmetric bounds reverse: shifts [-64, 63] becomes exponents [-63, 64]
    constexpr auto min_exponent() const noexcept -> int_t { return -max_shift(); }
    constexpr auto max_exponent() const noexcept -> int_t { return -min_shift(); }

    constexpr auto operator==(field_layout_t const&) const noexcept -> bool = default;
};

template <typename field_layout_t> struct segment_layout_t
{
    field_layout_t intermediate;
    field_layout_t final;

    constexpr auto operator==(segment_layout_t const&) const noexcept -> bool = default;
};

//
// unpacking
//

template <signed_integral t_significand_t> struct unpacked_field_t
{
    using significand_t = t_significand_t;

    significand_t significand;
    int_t shift;

    constexpr auto operator==(unpacked_field_t const&) const noexcept -> bool = default;
};

template <typename t_unpacked_field_t> struct field_unpacker_t
{
    using unpacked_field_t = t_unpacked_field_t;

    template <typename packed_field_t, typename field_layout_t>
    constexpr auto operator()(packed_field_t packed_field, field_layout_t layout) const noexcept -> unpacked_field_t
    {
        using significand_t = unpacked_field_t::significand_t;

        auto const shift_masked = packed_field & layout.shift_mask();
        int_t shift;
        if (layout.is_signed)
        {
            // use arithmetic shift to extend sign by msb into container's msb, then back
            auto const bit_padding = sizeof(int_t) * CHAR_BIT - layout.shift_width;
            shift = static_cast<int_t>(shift_masked << bit_padding) >> bit_padding;
        }
        else
        {
            shift = static_cast<int_t>(shift_masked);
        }

        // use arithmetic shift to extend sign
        auto const significand = static_cast<significand_t>(packed_field) >> layout.shift_width;

        return {
            .significand = significand,
            .shift = shift,
        };
    }
};

template <typename packed_segment_t, typename t_unpacked_segment_t, typename field_unpacker_t,
    segment_layout_t t_segment_layout>
struct segment_unpacker_t
{
    using unpacked_segment_t = t_unpacked_segment_t;
    using unpacked_field_t = field_unpacker_t::unpacked_field_t;

    static constexpr auto segment_layout = t_segment_layout;

    [[no_unique_address]] field_unpacker_t unpack_field;

    constexpr auto operator()(packed_segment_t const& packed_segment, int_t field_index) const noexcept
        -> unpacked_field_t
    {
        assert(0 <= field_index && field_index < dynamic_fields_per_segment);
        auto const layout
            = (field_index == dynamic_fields_per_segment - 1) ? segment_layout.final : segment_layout.intermediate;
        auto const packed_field = field_index == 0 ? packed_segment.d
            : field_index == 1                     ? packed_segment.c
                                                   : packed_segment.b;
        return unpack_field(packed_field, layout);
    }

    constexpr auto operator()(packed_segment_t const& packed_segment) const noexcept -> unpacked_segment_t
    {
        return unpacked_segment_t{
            .d = unpack_field(packed_segment.d, segment_layout.intermediate),
            .c = unpack_field(packed_segment.c, segment_layout.intermediate),
            .b = unpack_field(packed_segment.b, segment_layout.final),
            .g0 = packed_segment.g0,
        };
    }
};

//
// evaluation
//

/// evaluates gain from one local transfer cubic
///
/// Construction interpolates transfer, but runtime needs gain. Dividing a quantized T(x) by x would amplify error near
/// zero, so each transfer cubic is rewritten as
///
///     T(u) = a + u*S(u),  S(u) = b + c*u + d*u^2,  u = x - x0.
///
/// S(u) is the transfer secant from the segment origin, with S(0) = b. a = g0*x0, where g0 is the separately stored
/// gain anchor. At x0 == 0, a == 0 and G(x) = S(u), so no division is needed and S is gain itself.
///
/// For x0 > 0, G(x) = (g0*x0 + S(u)*u)/x. The runtime multiplies the narrow Horner accumulator H by the raw local
/// coordinate before the final dynamic shift aligns that product to the anchor product's radix, then divides once.
/// S itself is never aligned to y_t, so a secant outside y_t neither saturates nor overflows while the gain stays
/// representable. In this form, g0's quantization error is weighted by x0/x and the secant's by u/x, so neither is
/// amplified. The anchor product is exact, so x == x0 recovers g0 exactly.
///
/// The evaluator is trusted: it performs no range checks of its own. segment_validator_t proves every intermediate and
/// the output representable for the closed interval before a segment is admitted. Debug builds assert that the final
/// narrowing to y_t is exact. The proof depends on this evaluator's rounding modes; see segment_validator_t.
template <typename traits_t, is_fixed t_x_t, is_fixed t_y_t, auto rounding_mode = rounding_modes::shr::fast::nearest_up,
    auto division_rounding_mode = rounding_modes::div::fast::nearest_away>
struct segment_evaluator_t
{
    using x_t = t_x_t;
    using y_t = t_y_t;

    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using significand_t = traits_t::significand_t;

    using narrow_t = make_signed_t<significand_t>;
    using wide_t = widened_t<narrow_t>;
    using x_value_t = typename x_t::value_t;
    using y_value_t = typename y_t::value_t;
    using numerator_t = fixed::product_t<y_t, x_t>;
    using numerator_value_t = numerator_t::value_t;

    static constexpr auto shift_rounding_mode = rounding_mode;
    static constexpr auto quotient_rounding_mode = division_rounding_mode;

    static constexpr auto max_shift = static_cast<int_t>(sizeof(wide_t) * CHAR_BIT) - 1;
    static constexpr auto quotient_divide_shift = x_t::frac_bits - numerator_t::frac_bits + y_t::frac_bits;
    static_assert(quotient_divide_shift == 0);
    static_assert(signed_integral<x_value_t>);
    static_assert(signed_integral<y_value_t>);
    static_assert(sizeof(x_value_t) <= sizeof(narrow_t));
    static_assert(sizeof(y_value_t) <= sizeof(narrow_t));
    static_assert(std::same_as<numerator_value_t, wide_t>);

    constexpr auto operator()(unpacked_segment_t const& unpacked_segment, x_t x, x_t x0) const noexcept -> y_t
    {
        assert(x0 >= x_t{0});
        assert(x >= x0);

        auto const u = x_t::literal(subtract_wrap(x.value, x0.value));
        auto const accumulator = evaluate_horner(unpacked_segment, u);

        if (x0 == x_t{0}) return align_to_y(accumulator, unpacked_segment.b.shift);

        assert(x > x_t{0});

        // The weighted secant and the exact anchor share the numerator radix, x_frac + y_frac.
        auto const product = int_cast<wide_t>(widen(accumulator) * widen(u.value));
        auto const weighted = shifter_t<rounding_mode>{}.shift(product, -unpacked_segment.b.shift);
        auto const anchor = multiply(unpacked_segment.g0, x0);
        auto const numerator = add_wrap(anchor.value, weighted);

        // The quotient is computed in the wide type, so Debug builds can check its narrowing.
        return y_t::literal(int_cast<y_value_t>(
            division::divide<numerator_value_t, numerator_value_t, x_value_t, quotient_divide_shift, false>(
                numerator, x.value, division_rounding_mode)));
    }

private:
    constexpr auto evaluate_horner(unpacked_segment_t const& unpacked_segment, x_t u) const noexcept -> significand_t
    {
        auto accumulator = unpacked_segment.d.significand;
        accumulator = apply_coefficient(unpacked_segment.c.significand, unpacked_segment.d.shift, u, accumulator);
        return apply_coefficient(unpacked_segment.b.significand, unpacked_segment.c.shift, u, accumulator);
    }

    constexpr auto apply_coefficient(
        significand_t coeff, int_t relative_shift, x_t x, significand_t accumulator) const noexcept -> significand_t
    {
        auto const wide_product = widen(accumulator) * x.value;
        auto const aligned_product = shifter_t<rounding_mode>{}.template shr<narrow_t>(wide_product, relative_shift);
        return add_wrap(aligned_product, coeff);
    }

    /// narrows the aligned origin gain, which the validator proved representable
    constexpr auto align_to_y(significand_t accumulator, int_t shift) const noexcept -> y_t
    {
        return y_t::literal(int_cast<y_value_t>(shifter_t<rounding_mode>{}.shift(widen(accumulator), -shift)));
    }
};

/// outcome of validating a runtime segment over a closed coordinate interval
///
/// unsafe means the validator could not establish that the runtime arithmetic stays representable. range_unproved
/// means the arithmetic is proved safe, but a conservative proof that the induced gain stays inside y_t failed. It is a
/// proof failure, not a witnessed overflow: the encoded gain may still fit.
enum class segment_validation_t
{
    valid,
    unsafe,
    range_unproved,
};

/// proves runtime arithmetic safe and the induced gain inside y_t over a closed coordinate interval
///
/// The validator covers every raw local coordinate in [0, u_max], including the closing endpoint, and is shared by
/// construction and by the kernel's admission of published segments. It uses only additions, comparisons, and
/// multiplications, so it needs no double-width division, and it never throws.
///
/// The Horner steps are enclosed by bounds_propagator_t. The remaining obligations depend on the segment origin:
///
/// - At x0 == 0, S is gain. The final alignment of the accumulator enclosure must fit the wide type, or the segment is
///   unsafe. The aligned enclosure must lie inside y_t, or its range is unproved. Because the shifter is monotone and
///   rounds as the evaluator does, the aligned endpoints enclose the exact rounded runtime values, so no headroom is
///   needed.
/// - At x0 > 0, the weighted product shift(H*u) and the numerator g0*x0 + shift(H*u) must fit the wide type, or the
///   segment is unsafe. The fast divider then adds at most x/2 < 2^(n - 1) to a numerator magnitude of at most
///   2^(2n - 1), which always fits its unsigned double-width word. What remains is the quotient's range, proved with
///   two output units of headroom by bound_quotient(). The headroom is a sufficient margin for rounding, not the exact
///   set of representable gains.
///
/// A range proof first covers the whole interval. Its accumulator enclosure ignores the correlation between u and u^2,
/// so a curved segment near the output limit can fail it while its values fit. On failure, the proof is retried over
/// range_pieces contiguous closed pieces, or over every coordinate exactly when the interval has fewer than
/// range_pieces coordinates. A piece's enclosure lies inside the whole interval's, so pieces only tighten the proof.
/// If they still fail, the range remains unproved; no broader proof is attempted.
///
/// The proof assumes that bounds_propagator_t's shifter rounds exactly as the evaluator's shifts do, with a
/// nonnegative bias of at most half a unit, and that the evaluator's quotient rounds to nearest. Composition roots
/// pair the production evaluator with this validator under those assumptions.
template <typename traits_t, is_fixed x_t, is_fixed y_t, typename bounds_propagator_t> struct segment_validator_t
{
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using narrow_t = make_signed_t<typename traits_t::significand_t>;
    using wide_t = widened_t<narrow_t>;
    using x_value_t = x_t::value_t;
    using y_value_t = y_t::value_t;
    using numerator_t = fixed::product_t<y_t, x_t>;
    using bounds_t = integer_interval_t<narrow_t>;
    using aligned_bounds_t = integer_interval_t<wide_t>;

    static constexpr auto log2_range_pieces = 5;
    static constexpr auto range_pieces = narrow_t{1} << log2_range_pieces;
    static constexpr auto quotient_headroom = 2;

    static_assert(signed_integral<x_value_t>);
    static_assert(signed_integral<y_value_t>);
    static_assert(sizeof(x_value_t) <= sizeof(narrow_t));
    static_assert(sizeof(y_value_t) <= sizeof(narrow_t));
    static_assert(std::same_as<typename numerator_t::value_t, wide_t>);
    static_assert(x_t::frac_bits - numerator_t::frac_bits + y_t::frac_bits == 0);
    static_assert(max<narrow_t>() >= range_pieces);
    static_assert(max<y_value_t>() > quotient_headroom);

    [[no_unique_address]] bounds_propagator_t propagate;

    /// validates a packed segment through its unpacking interface
    template <typename segment_t>
    CRV_ALWAYS_INLINE constexpr auto operator()(segment_t const& segment, x_t width, x_t origin) const noexcept -> bool
    {
        return (*this)(segment.unpacked_segment(), width, origin);
    }

    /// admits the segment only when classify() proves it valid
    constexpr auto operator()(unpacked_segment_t const& unpacked_segment, x_t u_max, x_t x0) const noexcept -> bool
    {
        return classify(unpacked_segment, u_max, x0) == segment_validation_t::valid;
    }

    /// proves the segment over every local coordinate in [0, u_max], reporting why a proof failed
    constexpr auto classify(unpacked_segment_t const& unpacked_segment, x_t u_max, x_t x0) const noexcept
        -> segment_validation_t
    {
        using enum segment_validation_t;

        if (u_max < x_t{0} || x0 < x_t{0}) return unsafe;
        if (u_max.value > max<x_value_t>() - x0.value) return unsafe;
        auto const width = int_cast<narrow_t>(u_max.value);
        auto const whole = bounds_t{.lower = 0, .upper = width};

        if (x0 == x_t{0})
        {
            auto const bound_piece
                = [&](bounds_t coordinates) noexcept { return bound_origin_gain(unpacked_segment, coordinates); };
            auto const verdict = bound_piece(whole);
            if (verdict != range_unproved) return verdict;
            return tighten_range(width, bound_piece);
        }

        auto accumulator = bounds_t{};
        if (!try_enclose_accumulator(unpacked_segment, whole, accumulator)) return unsafe;
        auto weighted = aligned_bounds_t{};
        if (!propagate.try_weight(accumulator, unpacked_segment.b.shift, whole, weighted)) return unsafe;

        // The anchor product is exact: |g0| <= 2^(n - 1) and 0 < x0 < 2^(n - 1) for an n-bit narrow type.
        auto const anchor = int_cast<wide_t>(int_cast<wide_t>(unpacked_segment.g0.value) * int_cast<wide_t>(x0.value));
        auto numerator = aligned_bounds_t{};
        if (!try_add_anchor(anchor, weighted, numerator)) return unsafe;

        auto const verdict = bound_quotient(unpacked_segment, anchor, x0, whole, accumulator);
        if (verdict != range_unproved) return verdict;
        return tighten_range(width, [&](bounds_t coordinates) noexcept {
            auto piece_accumulator = bounds_t{};
            if (!try_enclose_accumulator(unpacked_segment, coordinates, piece_accumulator)) return unsafe;
            return bound_quotient(unpacked_segment, anchor, x0, coordinates, piece_accumulator);
        });
    }

private:
    /// retries a failed whole-interval range proof over pieces of [0, width]
    ///
    /// Fewer than range_pieces coordinates are each proved exactly. Otherwise, range_pieces contiguous pieces of width
    /// >> log2_range_pieces cover the interval, the last absorbing the remainder. The first piece that does not prove
    /// valid decides the verdict.
    template <typename bound_piece_t>
    constexpr auto tighten_range(narrow_t width, bound_piece_t const& bound_piece) const noexcept
        -> segment_validation_t
    {
        using enum segment_validation_t;

        if (width < range_pieces)
        {
            for (auto u = narrow_t{0}; u <= width; ++u)
            {
                if (auto const verdict = bound_piece(bounds_t{.lower = u, .upper = u}); verdict != valid)
                {
                    return verdict;
                }
            }
            return valid;
        }

        auto const piece_width = int_cast<narrow_t>(width >> log2_range_pieces);
        for (auto piece = narrow_t{0}; piece < range_pieces; ++piece)
        {
            auto const lower = int_cast<narrow_t>(piece * piece_width);
            auto const upper = piece + 1 == range_pieces ? width : int_cast<narrow_t>(lower + piece_width);
            if (auto const verdict = bound_piece(bounds_t{.lower = lower, .upper = upper}); verdict != valid)
            {
                return verdict;
            }
        }
        return valid;
    }

    /// encloses the narrow Horner accumulator over closed local coordinates, leaving result unchanged on failure
    constexpr auto try_enclose_accumulator(
        unpacked_segment_t const& unpacked_segment, bounds_t coordinates, bounds_t& result) const noexcept -> bool
    {
        auto bounds = bounds_t{.lower = unpacked_segment.d.significand, .upper = unpacked_segment.d.significand};
        if (!propagate.try_apply(bounds, unpacked_segment.c.significand, unpacked_segment.d.shift, coordinates))
        {
            return false;
        }
        if (!propagate.try_apply(bounds, unpacked_segment.b.significand, unpacked_segment.c.shift, coordinates))
        {
            return false;
        }
        result = bounds;
        return true;
    }

    /// proves the aligned origin gain inside y_t over closed local coordinates
    constexpr auto bound_origin_gain(unpacked_segment_t const& unpacked_segment, bounds_t coordinates) const noexcept
        -> segment_validation_t
    {
        using enum segment_validation_t;

        auto accumulator = bounds_t{};
        if (!try_enclose_accumulator(unpacked_segment, coordinates, accumulator)) return unsafe;
        auto aligned = aligned_bounds_t{};
        if (!propagate.try_align(accumulator, unpacked_segment.b.shift, aligned)) return unsafe;
        if (aligned.lower < int_cast<wide_t>(min<y_value_t>())) return range_unproved;
        if (aligned.upper > int_cast<wide_t>(max<y_value_t>())) return range_unproved;
        return valid;
    }

    /// proves every runtime quotient over closed local coordinates [a, b] leaves two output units of headroom
    ///
    /// For a fixed accumulator value h, f(u) = (g0*x0 + h*u*2^-shift)/(x0 + u) is monotone in u, because its
    /// derivative has the sign of h*2^-shift - g0. Over [a, b] it therefore lies between f(a) and f(b).
    /// f also increases with h for u >= 0, so the upper accumulator bound evaluated at both ends bounds every runtime
    /// quotient from above, and the lower bound from below.
    ///
    /// Rounding adds slack. The runtime weighted shift is off by at most half a numerator unit, which is at most
    /// 1/(2*x) <= 1/2 output unit because x >= x0 >= 1. Each endpoint's shifted numerator is off by at most another
    /// 1/2, and the nearest-rounded division adds at most 1/2. Two output units of headroom cover the total of 3/2.
    /// The checks multiply instead of dividing, so the kernel's validator needs no double-width division.
    constexpr auto bound_quotient(unpacked_segment_t const& unpacked_segment, wide_t anchor, x_t x0,
        bounds_t coordinates, bounds_t accumulator) const noexcept -> segment_validation_t
    {
        using enum segment_validation_t;

        if (auto const verdict = bound_quotient_at(unpacked_segment, anchor, x0, coordinates.lower, accumulator);
            verdict != valid)
        {
            return verdict;
        }
        return bound_quotient_at(unpacked_segment, anchor, x0, coordinates.upper, accumulator);
    }

    /// checks both accumulator bounds' quotients at one local coordinate against the headroom limits
    constexpr auto bound_quotient_at(unpacked_segment_t const& unpacked_segment, wide_t anchor, x_t x0, narrow_t u,
        bounds_t accumulator) const noexcept -> segment_validation_t
    {
        using enum segment_validation_t;

        auto const coordinate = bounds_t{.lower = u, .upper = u};
        auto upper = aligned_bounds_t{};
        auto lower = aligned_bounds_t{};
        if (!propagate.try_weight(bounds_t{.lower = accumulator.upper, .upper = accumulator.upper},
                unpacked_segment.b.shift, coordinate, upper))
        {
            return unsafe;
        }
        if (!propagate.try_weight(bounds_t{.lower = accumulator.lower, .upper = accumulator.lower},
                unpacked_segment.b.shift, coordinate, lower))
        {
            return unsafe;
        }
        auto numerator = aligned_bounds_t{};
        if (!try_add_anchor(anchor, aligned_bounds_t{.lower = lower.lower, .upper = upper.upper}, numerator))
        {
            return unsafe;
        }

        // |y limit| < 2^(n - 1) and x < 2^(n - 1), so the limits times x fit the wide type.
        auto const x = int_cast<wide_t>(int_cast<wide_t>(x0.value) + int_cast<wide_t>(u));
        auto const upper_limit = int_cast<wide_t>(int_cast<wide_t>(max<y_value_t>()) - quotient_headroom);
        auto const lower_limit = int_cast<wide_t>(int_cast<wide_t>(min<y_value_t>()) + quotient_headroom);
        if (numerator.upper > upper_limit * x) return range_unproved;
        if (numerator.lower < lower_limit * x) return range_unproved;
        return valid;
    }

    /// adds the exact anchor product to weighted bounds, leaving result unchanged if a sum leaves the wide type
    constexpr auto try_add_anchor(wide_t anchor, aligned_bounds_t weighted, aligned_bounds_t& result) const noexcept
        -> bool
    {
        if (anchor > 0 && weighted.upper > max<wide_t>() - anchor) return false;
        if (anchor < 0 && weighted.lower < min<wide_t>() - anchor) return false;
        result
            = {.lower = int_cast<wide_t>(anchor + weighted.lower), .upper = int_cast<wide_t>(anchor + weighted.upper)};
        return true;
    }
};

//
// orchestration
//

/// dynamically packed induced-gain segment occupying half a cache line
///
/// The packed fields are S(u) Horner coefficients. g0 stays as an ordinary y_t value with no dynamic-shift metadata.
template <typename traits_t, is_fixed t_x_t, typename t_segment_unpacker_t, typename t_segment_evaluator_t>
class segment_t
{
public:
    using x_t = t_x_t;
    using segment_unpacker_t = t_segment_unpacker_t;
    using segment_evaluator_t = t_segment_evaluator_t;
    using packed_segment_t = traits_t::packed_segment_t;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using y_t = segment_evaluator_t::y_t;

    static_assert(segment_unpacker_t::segment_layout.intermediate.max_shift() <= segment_evaluator_t::max_shift);
    static_assert(segment_unpacker_t::segment_layout.final.max_shift() <= segment_evaluator_t::max_shift);
    static_assert(-segment_unpacker_t::segment_layout.final.min_shift() <= segment_evaluator_t::max_shift);

    constexpr segment_t() noexcept : packed_segment_{} {}

    explicit constexpr segment_t(packed_segment_t packed_segment) noexcept : packed_segment_{packed_segment}
    {
        static_assert(std::is_trivially_copyable_v<segment_t>);
    }

    constexpr auto unpacked_segment() const noexcept -> unpacked_segment_t { return unpack_segment_(packed_segment_); }

    constexpr auto operator()(x_t x, x_t x0) const noexcept -> y_t
    {
        return evaluate_segment_(unpacked_segment(), x, x0);
    }

    /// compares stored coefficients; the unpacker and evaluator are stateless
    constexpr auto operator==(segment_t const& other) const noexcept -> bool
    {
        return packed_segment_ == other.packed_segment_;
    }

private:
    [[no_unique_address]] segment_unpacker_t unpack_segment_;
    [[no_unique_address]] segment_evaluator_t evaluate_segment_;
    packed_segment_t packed_segment_;
};

} // namespace crv::spline
