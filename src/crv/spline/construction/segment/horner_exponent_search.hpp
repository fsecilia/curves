// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/float_extraction.hpp>
#include <crv/math/int_traits.hpp>
#include <crv/math/integer.hpp>
#include <crv/math/limits.hpp>
#include <crv/spline/construction/segment/horner_candidate.hpp>
#include <crv/spline/horner_bounds.hpp>
#include <crv/spline/segment.hpp>
#include <algorithm>
#include <optional>

namespace crv::spline {

/// searches the finite exponent space for an encodable, arithmetically safe Horner chain
///
/// Each field's admissible exponents form an interval: nearest-even quantization into a signed field containing
/// zero cannot become unrepresentable as the exponent increases. The injected quantizer must satisfy this property
/// and agree with the candidate builder's coefficient quantization.
/// Intersect these intervals with the shift constraints, then visit every remaining allocation at most once.
/// Prefer the smallest sum of exponents, breaking ties with the finer final exponent, then the finer middle exponent.
/// This favors retaining precision across the chain instead of exhausting one coefficient's precision before
/// reconsidering another. It is a deterministic search order, not a bound on approximation error or a proof of
/// optimality. Only the injected candidate builder decides whole-segment arithmetic safety.
///
/// The search is deliberately not exhaustive. It continues past allocations that are unencodable or whose arithmetic
/// cannot be proved safe, but stops without a candidate at the first allocation whose arithmetic is safe and whose
/// output-range proof fails, even after earlier rejections of other kinds. That is a refinement-first policy, not a
/// proof that no allocation is admissible: a later allocation quantizes the coefficients differently and could pass,
/// and the range proof is conservative. Construction then refines the interval instead of trying progressively
/// coarser coefficients, which near a failed range proof have so far given degenerate encodings.
template <typename traits_t, is_fixed x_t, segment_layout_t segment_layout, typename coefficient_quantizer_t,
    typename candidate_builder_t>
struct horner_exponent_search_t
{
    using y_t = traits_t::y_t;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using result_t = std::optional<unpacked_segment_t>;
    using exponent_arithmetic_t = widened_t<int_t>;
    using range_t = integer_interval_t<exponent_arithmetic_t>;
    using field_layout_t = spline::field_layout_t<typename traits_t::packed_field_t>;
    using x_value_t = x_t::value_t;

    static constexpr auto layout = segment_layout;

    [[no_unique_address]] coefficient_quantizer_t quantize;
    [[no_unique_address]] candidate_builder_t build;

    /// returns the first admissible candidate in precision order, or no candidate after exhaustion or at the first
    /// allocation whose output range could not be proved
    template <signed_integral source_t>
    constexpr auto operator()(
        horner_terms_t<scaled_int_t<source_t>> const& source, y_t g0, x_t width, x_t origin) const noexcept -> result_t
    {
        if (width <= x_t{0} || origin < x_t{0} || width.value > max<x_value_t>() - origin.value) return std::nullopt;

        // Adjacent exponents differ by the packed shift minus the coordinate radix.
        auto const min_delta = widen(segment_layout.intermediate.min_shift()) - x_t::frac_bits;
        auto const max_delta = widen(segment_layout.intermediate.max_shift()) - x_t::frac_bits;
        auto b = exponent_range(-widen(segment_layout.final.max_shift()) - y_t::frac_bits,
            -widen(segment_layout.final.min_shift()) - y_t::frac_bits);
        auto c = exponent_range(b.lower - max_delta, b.upper - min_delta);
        auto d = exponent_range(c.lower - max_delta, c.upper - min_delta);
        if (!restrict_to_encodable(source.d, d, segment_layout.intermediate)
            || !restrict_to_encodable(source.c, c, segment_layout.intermediate)
            || !restrict_to_encodable(source.b, b, segment_layout.final))
        {
            return std::nullopt;
        }

        // Propagate lower limits forward, then backward. A chain has no further lower-limit dependencies:
        // raising a predecessor by the backward constraint cannot raise its successor past its current limit.
        c.lower = std::max(c.lower, d.lower + min_delta);
        b.lower = std::max(b.lower, c.lower + min_delta);
        c.lower = std::max(c.lower, b.lower - max_delta);
        d.lower = std::max(d.lower, c.lower - max_delta);
        if (d.lower > d.upper || c.lower > c.upper || b.lower > b.upper) return std::nullopt;

        // The sum determines d once b and c are chosen. Derive the c limits from both shift constraints and
        // d's interval rather than building and rejecting candidates whose shifts cannot be packed.
        auto const min_sum = d.lower + c.lower + b.lower;
        auto const max_sum = d.upper + c.upper + b.upper;
        for (auto sum = min_sum; sum <= max_sum; ++sum)
        {
            auto const b_min = std::max(b.lower, sum - c.upper - d.upper);
            auto const b_max = std::min(b.upper, sum - c.lower - d.lower);
            for (auto eb = b_min; eb <= b_max; ++eb)
            {
                // c - d = 2*c + b - sum. Round the lower limit up and the upper limit down.
                auto const c_min
                    = std::max({c.lower, eb - max_delta, sum - eb - d.upper, (sum - eb + min_delta + 1) >> 1});
                auto const c_max = std::min({c.upper, eb - min_delta, sum - eb - d.lower, (sum - eb + max_delta) >> 1});
                for (auto ec = c_min; ec <= c_max; ++ec)
                {
                    auto const exponents = horner_exponents_t{
                        .d = int_cast<int_t>(sum - eb - ec),
                        .c = int_cast<int_t>(ec),
                        .b = int_cast<int_t>(eb),
                    };
                    auto const candidate = build(source, exponents, g0, width, origin);
                    if (candidate) return *candidate;
                    if (candidate.error() == horner_candidate_rejection_t::range_unproved) return std::nullopt;
                }
            }
        }
        return std::nullopt;
    }

private:
    /// intersects a widened interval with the exponent representation
    constexpr auto exponent_range(exponent_arithmetic_t lower, exponent_arithmetic_t upper) const noexcept -> range_t
    {
        return {std::max(lower, widen(min<int_t>())), std::min(upper, widen(max<int_t>()))};
    }

    /// locates the finest encodable exponent using the monotonic coefficient quantizer
    template <signed_integral source_t>
    constexpr auto restrict_to_encodable(
        scaled_int_t<source_t> source, range_t& range, field_layout_t layout) const noexcept -> bool
    {
        if (range.lower > range.upper) return false;
        auto const lower = layout.min_significand();
        auto const upper = layout.max_significand();
        if (!quantize(source, int_cast<int_t>(range.upper), lower, upper)) return false;
        auto first = range.lower;
        auto last = range.upper;
        while (first < last)
        {
            auto const middle = first + (last - first) / 2;
            if (quantize(source, int_cast<int_t>(middle), lower, upper)) last = middle;
            else first = middle + 1;
        }
        range.lower = first;
        return true;
    }
};

} // namespace crv::spline
