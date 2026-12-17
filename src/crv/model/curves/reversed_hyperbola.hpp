// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/domain.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <vector>

namespace crv::model::curves {

/// left branch of a hyperbola with a finite input pole
///
///     f(x) = c/(a - x)
///     f'(x) = c/(a - x)^2 = f(x)/(a - x)
///
/// a is the pole speed and c is the numerator. The curve starts at f(0) = c/a, not at zero.
///
/// The mathematical domain is [0, a). The last representable input is the immediate predecessor of a. For the smallest
/// positive a, that is 0, and the domain is the single point [0, 0]. The pole bounds the domain, so it is not an
/// interior critical point.
///
/// The output can overflow before the pole when c is large. It can also stay finite at the last input when c is
/// moderate, because the distance to the pole is never zero there.
struct reversed_hyperbola_t
{
    template <std::floating_point real_t> struct params_t
    {
        using curve_t = reversed_hyperbola_t;

        real_t pole_speed;
        real_t numerator;

        constexpr auto operator==(params_t const&) const noexcept -> bool = default;
    };

    template <std::floating_point t_scalar_t> class evaluator_t
    {
    public:
        using curve_t = reversed_hyperbola_t;
        using scalar_t = t_scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        explicit evaluator_t(params_t<scalar_t> const& params) noexcept : a_{params.pole_speed}, c_{params.numerator}
        {
            assert(std::isfinite(a_) && a_ > scalar_t{0} && "reversed_hyperbola_t: a must be finite and positive");
            assert(std::isfinite(c_) && c_ > scalar_t{0} && "reversed_hyperbola_t: c must be finite and positive");
        }

        [[nodiscard]] auto operator()(scalar_t input) const noexcept -> scalar_t
        {
            assert(input >= scalar_t{0} && "reversed_hyperbola_t: input must be nonnegative");
            assert(input < a_ && "reversed_hyperbola_t: input must be below the pole");
            return c_ / (a_ - input);
        }

        [[nodiscard]] auto operator()(jet_t input) const noexcept -> jet_t
        {
            auto const x = primal(input);
            auto const y = operator()(x);
            return {y, scale_tangent(tangent(input), y, a_ - x)};
        }

        /// nonnegative input coordinate below the pole
        [[nodiscard]] auto input_domain() const noexcept -> model::input_domain_t<scalar_t>
        {
            return {scalar_t{0}, std::nextafter(a_, scalar_t{0})};
        }

        /// no interior critical points
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

    private:
        /// multiplies the input tangent by the slope, y/distance
        ///
        /// Squaring the distance or forming the slope first can leave the representable range even when dx*y/distance
        /// is inside it. Instead, divide one factor by the distance, then multiply by the other. A distance below 1
        /// enlarges the quotient, so divide the smaller factor to avoid overflow. Otherwise, it shrinks the quotient,
        /// so divide the larger factor to avoid underflow.
        ///
        /// For a zero tangent and finite y, the quotient is always finite. That makes the result exactly zero, even
        /// where the slope is not representable.
        ///
        /// This covers normal operands. It does not recover digits that y or dx already lost to underflow, and it can
        /// still overflow early when the distance is subnormal and both factors are below 1.
        [[nodiscard]] static auto scale_tangent(scalar_t dx, scalar_t y, scalar_t distance) noexcept -> scalar_t
        {
            auto const enlarges = distance < scalar_t{1};
            auto const y_is_smaller = y < std::abs(dx);
            return y_is_smaller == enlarges ? y / distance * dx : dx / distance * y;
        }

        scalar_t a_;
        scalar_t c_;
    };
};

} // namespace crv::model::curves
