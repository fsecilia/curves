// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/quadrature/rules.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <concepts>
#include <limits>

namespace crv::shaping::transitions {

/// compact C-infinity NAST transition
///
/// The antiderivative has no closed form. On the lower half it is value(u)*u^2*ratio(u). Reflection supplies the upper
/// half. It is evaluated directly each time, so nothing is retained.
struct nast_t
{
    template <std::floating_point scalar_t> [[nodiscard]] auto value(scalar_t u) const noexcept -> scalar_t
    {
        if (u <= scalar_t{0}) return scalar_t{0};
        if (u >= scalar_t{1}) return scalar_t{1};

        auto const log_b_over_a = scalar_t{1} / u - scalar_t{1} / (scalar_t{1} - u);
        if (log_b_over_a >= scalar_t{0})
        {
            auto const exp_neg = std::exp(-log_b_over_a);
            return exp_neg / (scalar_t{1} + exp_neg);
        }

        auto const exp_pos = std::exp(log_b_over_a);
        return scalar_t{1} / (scalar_t{1} + exp_pos);
    }

    template <std::floating_point scalar_t>
    [[nodiscard]] auto value(jet_t<scalar_t> u) const noexcept -> jet_t<scalar_t>
    {
        auto const base_value = primal(u);
        return {value(base_value), derivative(base_value) * tangent(u)};
    }

    template <std::floating_point scalar_t> [[nodiscard]] auto derivative(scalar_t u) const noexcept -> scalar_t
    {
        if (u <= scalar_t{0} || u >= scalar_t{1}) return scalar_t{0};

        auto const base_value = value(u);
        if (base_value == scalar_t{0} || base_value == scalar_t{1}) return scalar_t{0};

        auto const complement = scalar_t{1} - u;
        auto const logit_slope = scalar_t{1} / (u * u) + scalar_t{1} / (complement * complement);
        return base_value * (scalar_t{1} - base_value) * logit_slope;
    }

    template <std::floating_point scalar_t> [[nodiscard]] auto antiderivative(scalar_t u) const noexcept -> scalar_t
    {
        auto constexpr midpoint = scalar_t{0.5};
        if (u <= scalar_t{0}) return scalar_t{0};
        if (u >= scalar_t{1}) return u - midpoint;
        if (u <= midpoint) return integrate_lower_half(u);
        return u - midpoint + integrate_lower_half(scalar_t{1} - u);
    }

    template <std::floating_point scalar_t>
    [[nodiscard]] auto antiderivative(jet_t<scalar_t> u) const noexcept -> jet_t<scalar_t>
    {
        auto const base_value = primal(u);
        return {antiderivative(base_value), value(base_value) * tangent(u)};
    }

    /// evaluates log(antiderivative(u)) for u in [0, 1], including where antiderivative(u) underflows
    ///
    ///     log J(u) = log H(u) + 2*log(u) + log Q(u)
    ///     d(log J)/du = H(u)/J(u) = 1/(u^2*Q(u))
    ///
    /// H is value(), J is antiderivative(), and Q is ratio().
    ///
    /// The logarithm is near -1/u, so it overflows to negative infinity below about 6e-309 in binary64. The slope
    /// overflows sooner. Both bounds of the support are included because an input inside a scaled support can round to
    /// either.
    template <std::floating_point scalar_t>
    [[nodiscard]] auto log_antiderivative(jet_t<scalar_t> u) const noexcept -> jet_t<scalar_t>
    {
        auto const base_value = primal(u);
        assert(base_value >= scalar_t{0} && base_value <= scalar_t{1} && "nast_t: u must be in [0, 1]");
        if (base_value == scalar_t{0})
        {
            return {-std::numeric_limits<scalar_t>::infinity(), std::numeric_limits<scalar_t>::infinity()};
        }

        if (base_value <= scalar_t{0.5})
        {
            // u^2 can underflow where the slope is representable, so divide by each factor in turn
            auto const q = ratio(base_value);
            return {log_value_lower_half(base_value) + scalar_t{2} * std::log(base_value) + std::log(q),
                tangent(u) / base_value / base_value / q};
        }

        auto const integral = antiderivative(base_value);
        return {std::log(integral), value(base_value) / integral * tangent(u)};
    }

private:
    /// log(value(u)) on (0, 1/2], including where value(u) underflows
    template <std::floating_point scalar_t>
    [[nodiscard]] static auto log_value_lower_half(scalar_t u) noexcept -> scalar_t
    {
        auto const log_b_over_a = scalar_t{1} / u - scalar_t{1} / (scalar_t{1} - u);
        return -log_b_over_a - std::log1p(std::exp(-log_b_over_a));
    }

    template <std::floating_point scalar_t>
    [[nodiscard]] auto integrate_lower_half(scalar_t u) const noexcept -> scalar_t
    {
        return value(u) * u * u * ratio(u);
    }

    /// conditioned ratio of the antiderivative to the value, Q(u) = J(u)/(u^2*H(u)), on (0, 1/2]
    ///
    /// J and H both underflow near zero, and u^2 does too, but Q falls only from 1 at zero to about 0.55 at 1/2. It
    /// supplies the antiderivative to full relative accuracy:
    ///
    ///     J(u) = H(u)*u^2*Q(u)
    ///
    /// Substituting t = 1/(1/u + z) turns the integrand's boundary layer at u into plain exponential decay:
    ///
    ///     Q(u) = integral over [0, inf) of (t/u)^2 * H(t)/H(u) dz
    ///
    /// t/u is 1/(1 + u*z). H(t)/H(u) is formed from the difference of the 2 logits, which is z plus a small correction.
    /// Nothing overflows or underflows for any positive u. The integrand has the same shape for every u, so fixed
    /// panels suffice.
    template <std::floating_point scalar_t> [[nodiscard]] static auto ratio(scalar_t u) noexcept -> scalar_t
    {
        // These edges reach binary64 rounding error with K15. Other precisions need their own, so reject them rather
        // than lose accuracy quietly. binary128 reaches 4e-33 with 24 panels.
        static_assert(std::numeric_limits<scalar_t>::digits == 53, "nast_t: panel edges are chosen for binary64");
        static constexpr auto panel_edges
            = std::array{scalar_t{0}, scalar_t{1.6}, scalar_t{5.8}, scalar_t{16}, scalar_t{42}};
        static constexpr auto rule = quadrature::rules::gauss_kronrod_t<scalar_t>{};

        assert(u > scalar_t{0} && u <= scalar_t{0.5} && "nast_t: u must be in (0, 1/2]");

        auto constexpr one = scalar_t{1};

        // b/a at u, the exponential of the negated logit
        auto const upper_odds = std::exp(one / (one - u) - one / u);

        auto const integrand = [&](scalar_t z) {
            auto const scale = one / (one + u * z);
            auto const t = u * scale;
            auto const decay = std::exp(-(z + (u - t) / ((one - u) * (one - t))));
            return scale * scale * decay * (one + upper_odds) / (one + upper_odds * decay);
        };

        auto result = scalar_t{};
        for (auto panel = 1uz; panel < panel_edges.size(); ++panel)
        {
            result += rule.integrate(panel_edges[panel - 1], panel_edges[panel], integrand);
        }
        return result;
    }
};

} // namespace crv::shaping::transitions
