// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/integral.hpp>
#include <compare>
#include <concepts>
#include <type_traits>
#include <utility>
#include <vector>

namespace crv::quadrature::construction {

// records a primary quadrature sample at its actual evaluated coordinate
template <typename scalar_t> struct sample_t
{
    scalar_t position;
    scalar_t value;

    constexpr auto operator<=>(sample_t const&) const noexcept = default;
    constexpr auto operator==(sample_t const&) const noexcept -> bool = default;
};

template <typename scalar_t> using samples_t = std::vector<sample_t<scalar_t>>;

// empty storage when samples are not recorded
struct no_samples_t
{
    constexpr auto operator<=>(no_samples_t const&) const noexcept = default;
    constexpr auto operator==(no_samples_t const&) const noexcept -> bool = default;
};

// couples a primary integral result with its construction-time observation storage
template <typename scalar_t, typename samples_t> struct primary_area_t
{
    scalar_t sum;
    [[no_unique_address]] samples_t samples{};
};

// couples a primary rule estimate with its construction-time observation storage
template <typename estimate_t, typename samples_t> struct primary_estimate_t
{
    estimate_t estimate;
    [[no_unique_address]] samples_t samples{};
};

template <typename scalar_t> using sampled_area_t = primary_area_t<scalar_t, samples_t<scalar_t>>;
template <typename estimate_t, typename scalar_t>
using sampled_estimate_t = primary_estimate_t<estimate_t, samples_t<scalar_t>>;

// construction integral that returns primary samples with each rule result
template <typename integral_t, typename scalar_t>
concept is_sampled_integral
    = classifies_geometry<integral_t, scalar_t> && requires(integral_t const& integral, scalar_t value) {
          typename integral_t::estimate_t;
          { integral.integrate(value, value) } -> std::same_as<sampled_area_t<scalar_t>>;
          { integral.estimate(value, value) } -> std::same_as<typename integral_t::estimate_t>;
      };

// admits either construction path without imposing sample recording on an integral
template <typename integral_t, typename scalar_t>
concept is_construction_integral = is_integral<integral_t, scalar_t> || is_sampled_integral<integral_t, scalar_t>;

// names the primary results for whichever construction path an integral takes
template <typename integral_t, typename scalar_t>
using primary_area_for_t = std::conditional_t<is_sampled_integral<integral_t, scalar_t>, sampled_area_t<scalar_t>,
    primary_area_t<scalar_t, no_samples_t>>;
template <typename integral_t, typename scalar_t>
using primary_estimate_for_t = std::conditional_t<is_sampled_integral<integral_t, scalar_t>,
    typename integral_t::estimate_t, primary_estimate_t<typename integral_t::estimate_t, no_samples_t>>;

// presents the two primary results in the same form for common construction arithmetic
template <std::floating_point scalar_t, is_construction_integral<scalar_t> integral_t>
constexpr auto primary_integral(integral_t const& integral, scalar_t left, scalar_t right)
    -> primary_area_for_t<integral_t, scalar_t>
{
    if constexpr (is_sampled_integral<integral_t, scalar_t>) return integral.integrate(left, right);
    else return {.sum = integral.integrate(left, right)};
}

template <std::floating_point scalar_t, is_construction_integral<scalar_t> integral_t>
constexpr auto primary_estimate(integral_t const& integral, scalar_t left, scalar_t right)
    -> primary_estimate_for_t<integral_t, scalar_t>
{
    if constexpr (is_sampled_integral<integral_t, scalar_t>) return integral.estimate(left, right);
    else return {.estimate = integral.estimate(left, right)};
}

// records observations into a single operation's sample set
template <typename scalar_t> struct sample_recorder_t
{
    samples_t<scalar_t>& samples;

    constexpr auto operator()(scalar_t position, scalar_t value) const -> void { samples.push_back({position, value}); }
};

// admits integrals whose rule accepts an observed integrand during construction
template <typename integral_t, typename scalar_t>
concept observes_samples = requires(integral_t const& integral, scalar_t value, samples_t<scalar_t>& samples) {
    { integral.integrate(value, value, sample_recorder_t<scalar_t>{samples}) } -> std::same_as<scalar_t>;
    {
        integral.estimate(value, value, sample_recorder_t<scalar_t>{samples})
    } -> std::same_as<typename integral_t::estimate_t>;
};

// collects samples from an existing integral without owning or changing it
//
// Each operation returns its own samples in evaluation order, including repeated coordinates. The adapter retains
// neither samples nor an observer. A failed operation publishes no sampled result.
template <typename t_integral_t>
    requires observes_samples<t_integral_t, typename t_integral_t::scalar_t>
class sampled_integral_t
{
public:
    using integral_t = t_integral_t;
    using scalar_t = integral_t::scalar_t;
    using estimate_t = sampled_estimate_t<typename integral_t::estimate_t, scalar_t>;
    using area_t = sampled_area_t<scalar_t>;

    constexpr explicit sampled_integral_t(integral_t& integral) noexcept : integral_{integral} {}

    constexpr auto integrate(scalar_t left, scalar_t right) const -> area_t
    {
        auto samples = samples_t<scalar_t>{};
        auto const sum = integral_.integrate(left, right, sample_recorder_t<scalar_t>{samples});
        return {.sum = sum, .samples = std::move(samples)};
    }

    constexpr auto estimate(scalar_t left, scalar_t right) const -> estimate_t
    {
        auto samples = samples_t<scalar_t>{};
        auto const estimate = integral_.estimate(left, right, sample_recorder_t<scalar_t>{samples});
        return {.estimate = estimate, .samples = std::move(samples)};
    }

    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
    {
        return integral_.resolves(left, right);
    }

    constexpr auto evaluate_integrand(scalar_t position) const -> scalar_t
    {
        return integral_.evaluate_integrand(position);
    }

private:
    integral_t const& integral_;
};

} // namespace crv::quadrature::construction
