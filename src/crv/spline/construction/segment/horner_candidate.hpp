// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/float_extraction.hpp>
#include <crv/math/int_traits.hpp>
#include <crv/math/integer.hpp>
#include <crv/spline/segment.hpp>
#include <expected>
#include <utility>

namespace crv::spline {

/// holds the three terms of S(u), in descending degree
template <typename term_t> struct horner_terms_t
{
    term_t d;
    term_t c;
    term_t b;

    constexpr auto operator==(horner_terms_t const&) const noexcept -> bool = default;
};

using horner_exponents_t = horner_terms_t<int_t>;

/// explains why one exponent allocation produced no candidate
///
/// range_unproved passes on the segment validator's verdict: this allocation's arithmetic is proved safe, but its
/// conservative output-range proof failed. It is not evidence that the encoded gain leaves y_t, nor that another
/// allocation would fail.
enum class horner_candidate_rejection_t
{
    unencodable,
    unsafe,
    range_unproved,
};

/// constructs an arithmetically safe encoding for one proposed exponent allocation
///
/// Each coefficient is quantized directly from its original extracted value. The exponent of the complete
/// accumulator after each step is the exponent of the incoming coefficient, including when that coefficient is
/// zero. The final shift aligns the whole accumulator to y_t; it never changes a coefficient's radix independently.
/// Rejection reports only why this allocation failed: it could not be encoded, its arithmetic could not be proved safe,
/// or its output range could not be proved. Acceptance establishes encodability and the runtime validator's invariant,
/// not approximation quality or optimality.
template <typename traits_t, is_fixed x_t, segment_layout_t segment_layout, typename coefficient_quantizer_t,
    typename segment_validator_t>
struct horner_candidate_builder_t
{
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using y_t = traits_t::y_t;
    using result_t = std::expected<unpacked_segment_t, horner_candidate_rejection_t>;
    using exponent_arithmetic_t = widened_t<int_t>;
    using field_layout_t = spline::field_layout_t<typename traits_t::packed_field_t>;

    [[no_unique_address]] coefficient_quantizer_t quantize;
    [[no_unique_address]] segment_validator_t validate;

    /// checks shifts, quantizes coefficients, and delegates whole-segment validation
    template <signed_integral source_t>
    constexpr auto operator()(horner_terms_t<scaled_int_t<source_t>> const& source, horner_exponents_t exponents,
        y_t g0, x_t width, x_t origin) const noexcept -> result_t
    {
        using enum horner_candidate_rejection_t;

        if (width <= x_t{0}) return std::unexpected{unencodable};

        // Widen before subtracting or negating: proposed exponents may be anywhere in int_t's range.
        auto const d_shift = widen(exponents.c) - widen(exponents.d) + x_t::frac_bits;
        auto const c_shift = widen(exponents.b) - widen(exponents.c) + x_t::frac_bits;
        auto const b_shift = -widen(exponents.b) - y_t::frac_bits;
        if (!is_shift_encodable(d_shift, segment_layout.intermediate)
            || !is_shift_encodable(c_shift, segment_layout.intermediate)
            || !is_shift_encodable(b_shift, segment_layout.final))
        {
            return std::unexpected{unencodable};
        }

        auto const d = quantize(source.d, exponents.d, segment_layout.intermediate.min_significand(),
            segment_layout.intermediate.max_significand());
        if (!d) return std::unexpected{unencodable};
        auto const c = quantize(source.c, exponents.c, segment_layout.intermediate.min_significand(),
            segment_layout.intermediate.max_significand());
        if (!c) return std::unexpected{unencodable};
        auto const b = quantize(
            source.b, exponents.b, segment_layout.final.min_significand(), segment_layout.final.max_significand());
        if (!b) return std::unexpected{unencodable};

        auto const candidate = unpacked_segment_t{
            .d = {.significand = *d, .shift = int_cast<int_t>(d_shift)},
            .c = {.significand = *c, .shift = int_cast<int_t>(c_shift)},
            .b = {.significand = *b, .shift = int_cast<int_t>(b_shift)},
            .g0 = g0,
        };
        switch (validate.classify(candidate, width, origin))
        {
            case segment_validation_t::valid: return candidate;
            case segment_validation_t::unsafe: return std::unexpected{unsafe};
            case segment_validation_t::range_unproved: return std::unexpected{range_unproved};
        }
        std::unreachable();
    }

private:
    constexpr auto is_shift_encodable(exponent_arithmetic_t shift, field_layout_t layout) const noexcept -> bool
    {
        return layout.min_shift() <= shift && shift <= layout.max_shift();
    }
};

} // namespace crv::spline
