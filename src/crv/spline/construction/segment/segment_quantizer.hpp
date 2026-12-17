// SPDX-License-Identifier: MIT

/// \file
/// \brief compiles a floating transfer cubic into the fixed induced-gain segment representation
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/polynomial.hpp>
#include <crv/spline/construction/segment/horner_candidate.hpp>
#include <cmath>
#include <optional>

namespace crv::spline {

/// compiles a transfer cubic and exact left derivative into the fixed induced-gain segment
///
/// Searches for an encoding of S(u) = b + c*u + d*u^2. The constant a is stored separately as g0 = a/x0 in y_t,
/// so it does not enter coefficient quantization. It does participate in the search's arithmetic safety check.
/// At x0 == 0, transfer requires a == 0 and g0 is unused.
template <typename t_unpacked_segment_t, typename float_extractor_t, typename exponent_search_t, is_fixed t_x_t>
struct segment_quantizer_t
{
    using unpacked_segment_t = t_unpacked_segment_t;
    using y_t = unpacked_segment_t::y_t;
    using scalar_t = float_extractor_t::scalar_t;
    using cubic_t = cubic_t<scalar_t>;
    using scaled_int_t = float_extractor_t::scaled_int_t;
    using x_t = t_x_t;
    using result_t = exponent_search_t::result_t;

    static constexpr auto segment_layout = exponent_search_t::layout;

    [[no_unique_address]] float_extractor_t extract_float;
    [[no_unique_address]] exponent_search_t search;

    /// checks whether the gain anchor source can be converted to y_t
    constexpr auto is_g0_representable(cubic_t const& cubic, x_t x0) const noexcept -> bool
    {
        assert(x0 >= x_t{0});
        if (x0 == x_t{0}) return true;
        return fixed_converter_t<y_t>{}.is_representable(gain_anchor_source(cubic, x0));
    }

    /// searches with the original extracted coefficients and separately quantized gain anchor
    ///
    /// A nonfinite coefficient that the encoding needs has no encoding, so it gives an empty result. That keeps float
    /// extraction safe, but it does not check the whole cubic: the linear coefficient is never read.
    ///
    /// \pre is_g0_representable(cubic, x0)
    constexpr auto operator()(cubic_t const& cubic, scalar_t left_endpoint_derivative, x_t width, x_t x0) const noexcept
        -> result_t
    {
        assert(width > x_t{0});
        assert(x0 >= x_t{0});
        assert(x0 != x_t{0} || cubic[3] == scalar_t{0});
        using std::isfinite;
        if (!isfinite(cubic[0]) || !isfinite(cubic[1]) || !isfinite(left_endpoint_derivative)) return std::nullopt;

        auto const g0 = x0 == x_t{0} ? y_t{0} : to_fixed<y_t>(gain_anchor_source(cubic, x0));
        auto const source = horner_terms_t<scaled_int_t>{
            .d = extract_float(cubic[0]),
            .c = extract_float(cubic[1]),
            .b = extract_float(left_endpoint_derivative),
        };
        return search(source, g0, width, x0);
    }

private:
    constexpr auto gain_anchor_source(cubic_t const& cubic, x_t x0) const noexcept -> scalar_t
    {
        assert(x0 > x_t{0});
        return cubic[3] / from_fixed<scalar_t>(x0);
    }
};

} // namespace crv::spline
