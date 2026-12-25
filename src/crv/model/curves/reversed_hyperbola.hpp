// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/curves/concepts.hpp>
#include <crv/model/domain.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <limits>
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

        explicit evaluator_t(params_t<scalar_t> const& params) noexcept
            : a_{params.pole_speed}, c_{params.numerator}, log_a_{std::log(params.pole_speed)}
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
            return {operator()(x), scale_tangent(tangent(input), a_ - x)};
        }

        /// evaluates from log(x); a jet carries log(x) and d(log x)
        ///
        /// Only x/a has to be representable, not x. The result is NaN too close to the pole, where the error in log(x)
        /// would dominate it. Elsewhere, that error costs at most sqrt(epsilon) of the value and twice that of the
        /// slope.
        [[nodiscard]] auto evaluate_log(scalar_t log_x) const noexcept -> scalar_t
        {
            return c_ / a_ / pole_distance(log_x);
        }

        [[nodiscard]] auto evaluate_log(jet_t log_x) const noexcept -> jet_t
        {
            // df/d(log x) = f*t/(1 - t), with t = x/a
            auto const distance = pole_distance(primal(log_x));
            auto const y = c_ / a_ / distance;
            return {y, y * (std::exp(primal(log_x) - log_a_) / distance * tangent(log_x))};
        }

        /// nonnegative input coordinate below the pole
        [[nodiscard]] auto input_domain() const noexcept -> model::input_domain_t<scalar_t>
        {
            return {scalar_t{0}, std::nextafter(a_, scalar_t{0})};
        }

        /// no interior critical points
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

    private:
        /// distance to the pole as a fraction of a, 1 - x/a, or NaN if log(x) does not determine it
        ///
        /// A small relative change e in x changes the distance, and with it the value, by about e/distance relative.
        /// The error in log(x) is such a change, and the lost digits are not in log(x), so no formula recovers them.
        /// Accept a distance only if at least half of its digits are certain: e/distance <= sqrt(epsilon). Past the
        /// pole, the distance is negative and is rejected too.
        [[nodiscard]] auto pole_distance(scalar_t log_x) const noexcept -> scalar_t
        {
            using limits_t = std::numeric_limits<scalar_t>;

            auto const distance = -std::expm1(log_x - log_a_);
            auto const least = log_coordinate_error_bound<scalar_t> / std::sqrt(limits_t::epsilon());
            return distance >= least ? distance : limits_t::quiet_NaN();
        }

        /// multiplies the input tangent by the slope, c/distance^2
        ///
        /// The product can be representable even when f(x), the slope, or the squared distance is not. Split each
        /// factor into a significand in [1/2, 1) and a power of 2. The significands combine to a magnitude in (1/4, 4),
        /// and the exponents add far inside the range of int. Only the final ldexp can overflow or underflow, and it
        /// does so only when the result does. A zero tangent has a zero significand, so it stays exactly zero.
        ///
        /// Start from c rather than f(x). Scaling cannot recover digits that f(x) already lost to underflow.
        [[nodiscard]] auto scale_tangent(scalar_t dx, scalar_t distance) const noexcept -> scalar_t
        {
            auto dx_exponent = 0;
            auto c_exponent = 0;
            auto distance_exponent = 0;
            auto const dx_significand = std::frexp(dx, &dx_exponent);
            auto const c_significand = std::frexp(c_, &c_exponent);
            auto const distance_significand = std::frexp(distance, &distance_exponent);

            return std::ldexp(c_significand / distance_significand * dx_significand / distance_significand,
                c_exponent - 2 * distance_exponent + dx_exponent);
        }

        scalar_t a_;
        scalar_t c_;
        scalar_t log_a_;
    };
};

} // namespace crv::model::curves
