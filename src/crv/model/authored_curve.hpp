// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve configuration to validated mathematical curve
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/authored_parameter.hpp>
#include <crv/model/curves.hpp>
#include <concepts>
#include <expected>
#include <tuple>
#include <utility>
#include <variant>

namespace crv::model {

namespace detail {

template <typename configs_t> struct authored_curve_error_f;

// A curve's error type does not depend on its scalar, so any scalar names it.
template <typename... configs_t> struct authored_curve_error_f<std::tuple<configs_t...>>
{
    using type
        = std::variant<curves::authored_parameter_error_t, typename configs_t::template curve_t<float_t>::error_t...>;
};

} // namespace detail

/// reason that an authored config does not produce a curve
///
/// An authored parameter can fail on its own. Otherwise, the error comes from the curve that rejected the params, and
/// its type identifies that curve. Every curve in curve_configs_t has an alternative here.
using authored_curve_error_t = detail::authored_curve_error_f<curve_configs_t>::type;

/// creates the concrete curve that a specific config authors
///
/// This is the only route from an authored config to a curve. It converts the config to the curve's own params and lets
/// the curve admit or reject them. The compiler and the preview share it, so they accept the same configs for the same
/// reasons.
template <std::floating_point t_scalar_t> struct authored_curve_factory_t
{
    using scalar_t = t_scalar_t;
    using error_t = authored_curve_error_t;

    template <typename config_t> using curve_t = config_t::template curve_t<scalar_t>;
    template <typename config_t> using result_t = std::expected<curve_t<config_t>, error_t>;

    template <typename config_t> [[nodiscard]] auto operator()(config_t const& config) const -> result_t<config_t>
    {
        return create_from<config_t>(to_params<scalar_t>(config));
    }

private:
    /// constructs from params that every constrained config converts to
    template <typename config_t, typename params_t>
    static auto create_from(params_t const& params) -> result_t<config_t>
    {
        auto result = curve_t<config_t>::construct(params);
        if (!result) return std::unexpected{error_t{result.error()}};
        return *std::move(result);
    }

    /// constructs from a conversion that may have failed, with a variant of the reasons
    template <typename config_t, typename params_t, typename conversion_error_t>
    static auto create_from(std::expected<params_t, conversion_error_t> const& params) -> result_t<config_t>
    {
        if (!params)
        {
            return std::visit([](auto const& error) -> result_t<config_t> { return std::unexpected{error_t{error}}; },
                params.error());
        }
        return create_from<config_t>(*params);
    }
};

} // namespace crv::model
