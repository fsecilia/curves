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
#include <limits>
#include <vector>

namespace crv::model::curves {

/// exponential curve through the origin
///
///     f(x) = expm1(x/p) = exp(x/p) - 1
///     f'(x) = exp(x/p)/p = (f(x) + 1)/p
///
/// p is the speed scale. The slope at the origin is 1/p, and f(x) + 1 grows by a factor of e every p.
///
/// The output is unbounded, but the curve has no finite pole. Every nonnegative finite input is in the domain, even
/// though the output overflows once x/p exceeds the log of the largest finite scalar. For p < 1, the slope overflows
/// before the value does.
///
/// Rounding x/p limits accuracy at large outputs. A relative error of e in the quotient becomes a relative error of
/// about e*x/p in exp(x/p).
struct expm1_t
{
    template <std::floating_point real_t> struct params_t
    {
        using curve_t = expm1_t;

        real_t speed_scale;

        constexpr auto operator==(params_t const&) const noexcept -> bool = default;
    };

    template <std::floating_point t_scalar_t> class evaluator_t
    {
    public:
        using curve_t = expm1_t;
        using scalar_t = t_scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        explicit evaluator_t(params_t<scalar_t> const& params) noexcept : p_{params.speed_scale}
        {
            assert(std::isfinite(p_) && p_ > scalar_t{0} && "expm1_t: p must be finite and positive");
        }

        [[nodiscard]] auto operator()(scalar_t input) const noexcept -> scalar_t
        {
            assert(input >= scalar_t{0} && "expm1_t: input must be nonnegative");
            return std::expm1(input / p_);
        }

        [[nodiscard]] auto operator()(jet_t input) const noexcept -> jet_t
        {
            auto const y = operator()(primal(input));
            return {y, scale_tangent(tangent(input), y)};
        }

        /// finite nonnegative input coordinate
        [[nodiscard]] constexpr auto input_domain() const noexcept -> model::input_domain_t<scalar_t>
        {
            return {scalar_t{0}, std::numeric_limits<scalar_t>::max()};
        }

        /// no interior critical points
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

    private:
        /// multiplies the input tangent by the slope, (y + 1)/p
        ///
        /// The growth factor y + 1 is at least 1. Dividing it by p < 1 can overflow even when a small tangent would
        /// bring the product back into range, so divide the tangent instead. Then the quotient overflows only if the
        /// product does. Dividing the tangent by p >= 1 can underflow before a large growth factor restores it, so
        /// divide the growth factor instead.
        ///
        /// For a zero tangent and finite y, the quotient is always finite. That makes the result exactly zero, even
        /// where the slope is not representable.
        ///
        /// This covers normal operands. A subnormal tangent can still lose digits when the quotient stays subnormal.
        [[nodiscard]] auto scale_tangent(scalar_t dx, scalar_t y) const noexcept -> scalar_t
        {
            auto const growth = y + scalar_t{1};
            return p_ < scalar_t{1} ? dx / p_ * growth : growth / p_ * dx;
        }

        scalar_t p_;
    };
};

} // namespace crv::model::curves
