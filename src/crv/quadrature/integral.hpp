// SPDX-License-Identifier: MIT

/// \file
/// \brief integral combined from a rule and integrand
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <concepts>
#include <utility>

namespace crv::quadrature {

/// rule that classifies its own sampling geometry
template <typename rule_t, typename scalar_t>
concept classifies_geometry = requires(rule_t const& rule, scalar_t value) {
    { rule.resolves(value, value) } noexcept -> std::same_as<bool>;
};

/// integral with the geometric classification required by adaptive construction
///
/// Construction needs the integral's own sampling-geometry classification to decide whether an estimate can serve as a
/// baseline. There is no default: a substitute that cannot classify its geometry is not an adaptive integral.
template <typename integral_t, typename scalar_t>
concept is_integral
    = classifies_geometry<integral_t, scalar_t> && requires(integral_t const& integral, scalar_t value) {
          typename integral_t::estimate_t;
          { integral.estimate(value, value) } -> std::same_as<typename integral_t::estimate_t>;
          { integral.integrate(value, value) } -> std::same_as<scalar_t>;
      };

template <typename t_integrand_t, typename t_rule_t> class integral_t
{
public:
    using integrand_t = t_integrand_t;
    using rule_t = t_rule_t;
    using scalar_t = rule_t::scalar_t;
    using estimate_t = rule_t::estimate_t;

private:
    // forwards the value unchanged after observing the original integrand evaluation
    template <typename observer_t> struct observed_integrand_t
    {
        integrand_t const& integrand;
        observer_t& observer;

        constexpr auto operator()(scalar_t position) const
        {
            auto const value = integrand(position);
            observer(position, value);
            return value;
        }
    };

public:
    constexpr integral_t(integrand_t integrand, rule_t rule) noexcept
        : integrand_{std::move(integrand)}, rule_{std::move(rule)}
    {}

    /// integrates over [left, right], returns sum and error
    constexpr auto estimate(scalar_t left, scalar_t right) const -> estimate_t
    {
        return rule_.estimate(left, right, integrand_);
    }

    // estimates with an observer called after each successful integrand evaluation
    template <typename observer_t>
        requires std::invocable<observer_t&, scalar_t, scalar_t>
        && requires(rule_t const& rule, scalar_t value, observed_integrand_t<observer_t> const& observed) {
               { rule.estimate(value, value, observed) } -> std::same_as<estimate_t>;
           }
    constexpr auto estimate(scalar_t left, scalar_t right, observer_t&& observer) const -> estimate_t
    {
        return rule_.estimate(left, right, observed_integrand_t<observer_t>{integrand_, observer});
    }

    /// integrates over [left, right], returns sum
    constexpr auto integrate(scalar_t left, scalar_t right) const -> scalar_t
    {
        return rule_.integrate(left, right, integrand_);
    }

    // integrates with an observer called after each successful integrand evaluation
    template <typename observer_t>
        requires std::invocable<observer_t&, scalar_t, scalar_t>
        && requires(rule_t const& rule, scalar_t value, observed_integrand_t<observer_t> const& observed) {
               { rule.integrate(value, value, observed) } -> std::same_as<scalar_t>;
           }
    constexpr auto integrate(scalar_t left, scalar_t right, observer_t&& observer) const -> scalar_t
    {
        return rule_.integrate(left, right, observed_integrand_t<observer_t>{integrand_, observer});
    }

    /// evaluates the interval mean of the integrand over [left, right]
    constexpr auto average(scalar_t left, scalar_t right) const -> scalar_t
    {
        return rule_.average(left, right, integrand_);
    }

    /// classifies whether the rule's sample coordinates resolve [left, right]
    ///
    /// Available only when the rule provides the classification, so direct use with a rule that lacks it still works.
    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
        requires classifies_geometry<rule_t, scalar_t>
    {
        return rule_.resolves(left, right);
    }

    /// evaluates integrand at a point
    constexpr auto evaluate_integrand(scalar_t position) const -> scalar_t { return integrand_(position); }

private:
    integrand_t integrand_;
    rule_t rule_;
};

} // namespace crv::quadrature
