// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/shaping/transitions/smootherstep.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <concepts>
#include <expected>
#include <vector>

namespace crv::shaping::transforms {

enum class onset_fade_error_t : uint8_t
{
    begin_not_finite,
    begin_negative,
    support_limit_not_finite,
    support_limit_not_positive,
    support_not_representable,
};

/// fades in a curve's departure from its held value just past an offset
///
/// A domain warp holds a curve at its origin value, then releases it. Many curves leave their origin so steeply that a
/// smooth release does not flatten them: a small power stays vertical there. Slowing the input cannot fix that for
/// every curve, but scaling the departure can. For a hold that ends at b, a support of width d, held value f(b), and
/// the C2 transition s:
///
///     u = (x - b)/d
///     g(x) = f(b) + s(u)*(f(x) - f(b))
///     g'(x) = s(u)*f'(x) + (s'(u)/d)*(f(x) - f(b))
///
/// s leaves 0 like u^3, so g starts flat to 2nd order however steep f is. s reaches 1 with zero slope, so g meets f in
/// value and slope at the end of the support. Outside the support, the curve is evaluated unchanged.
///
/// This is part of the shape of an offset, not an approximation of one. It also removes a small area. Where f is an
/// authored sensitivity, output speed past the support is lower by that area, which is at most half of the literal
/// departure's area across the support.
///
/// The support is max_width wide. That is narrow enough not to be felt and wide enough for later stages to resolve. It
/// ends early at a limit supplied by the caller, usually the end of the mapped domain. The curve then keeps its value
/// and slope there, which matters to anything that extrapolates from that point.
template <std::floating_point t_scalar_t> class onset_fade_t
{
public:
    using scalar_t = t_scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using construction_result_t = std::expected<onset_fade_t, onset_fade_error_t>;

    static constexpr auto max_width = scalar_t{1} / scalar_t{512};

    /// starts the support at begin and ends it at support_limit or max_width later, whichever is first
    ///
    /// A limit at or before begin does not apply, because the support lies wholly beyond it.
    [[nodiscard]] static auto construct(scalar_t begin, scalar_t support_limit) -> construction_result_t
    {
        using enum onset_fade_error_t;

        if (!std::isfinite(begin)) return std::unexpected{begin_not_finite};
        if (begin < scalar_t{0}) return std::unexpected{begin_negative};
        if (!std::isfinite(support_limit)) return std::unexpected{support_limit_not_finite};
        if (support_limit <= scalar_t{0}) return std::unexpected{support_limit_not_positive};

        auto const unlimited_end = begin + max_width;
        auto const end = begin < support_limit ? std::min(unlimited_end, support_limit) : unlimited_end;
        if (end <= begin) return std::unexpected{support_not_representable};

        return onset_fade_t{begin, end};
    }

    /// \pre the curve holds one value with zero slope from 0 through begin
    template <typename curve_t> [[nodiscard]] auto apply(curve_t const& curve, scalar_t input) const -> scalar_t
    {
        assert(std::isfinite(input) && "onset_fade_t: input must be finite");
        if (!is_inside_support(input)) return curve(input);

        auto const held = curve(begin_);
        return held + transition_.value(to_unit(input)) * (curve(input) - held);
    }

    /// \pre the curve holds one value with zero slope from 0 through begin
    template <typename curve_t> [[nodiscard]] auto apply(curve_t const& curve, jet_t input) const -> jet_t
    {
        auto const input_value = primal(input);
        assert(std::isfinite(input_value) && "onset_fade_t: jet primal must be finite");
        if (!is_inside_support(input_value)) return curve(input);

        auto const held = curve(begin_);
        auto const output = curve(input);
        auto const departure = primal(output) - held;
        auto const u = to_unit(input_value);
        auto const weight = transition_.value(u);
        auto const weight_slope = transition_.derivative(u) / width_;
        return {held + weight * departure, weight * tangent(output) + weight_slope * departure * tangent(input)};
    }

    /// both ends of the support
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {begin_, end_}; }

    constexpr auto operator==(onset_fade_t const& other) const noexcept -> bool
    {
        return begin_ == other.begin_ && end_ == other.end_;
    }

private:
    constexpr onset_fade_t(scalar_t begin, scalar_t end) noexcept : begin_{begin}, end_{end}, width_{end - begin} {}

    [[nodiscard]] constexpr auto is_inside_support(scalar_t input) const noexcept -> bool
    {
        return begin_ < input && input < end_;
    }

    [[nodiscard]] constexpr auto to_unit(scalar_t input) const noexcept -> scalar_t
    {
        return (input - begin_) / width_;
    }

    scalar_t begin_;
    scalar_t end_;
    scalar_t width_; // measured between the rounded ends, so the support maps onto [0, 1]
    [[no_unique_address]] transitions::smootherstep_t transition_{};
};

} // namespace crv::shaping::transforms
