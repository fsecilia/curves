// SPDX-License-Identifier: MIT

/// \file
/// \brief constructs the common shaping that runs before checked evaluation
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/concepts.hpp>
#include <crv/model/config.hpp>
#include <crv/shaping/input_affine_curve.hpp>
#include <crv/shaping/transforms/input_affine.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <expected>
#include <utility>

namespace crv::model::construction {

enum class common_input_error_t : uint8_t
{
    input_scale_not_finite,
};

/// composes the authored input scale over a validated curve
///
/// The result is h(v) = f(s*v), where v is the physical input speed. Its domain is every v that the scale maps into
/// the domain of f, so a large enough scale can leave part of the construction domain uncovered. The output builder
/// requires that coverage and reports when it is missing, so it is not checked here.
///
/// The result is not checked yet, because shaping that nests inside checked evaluation composes over it. It can still
/// evaluate from a logarithm if the curve can, which a domain warp needs near its onset. A checked curve cannot.
///
/// A scale of 1 is composed like any other. It changes neither the input nor its tangent, so the result is exactly f.
template <std::floating_point t_scalar_t> struct common_input_builder_t
{
    using scalar_t = t_scalar_t;
    using error_t = common_input_error_t;
    using input_scale_t = shaping::transforms::input_affine_t<scalar_t>;

    template <typename curve_t>
        requires curves::is_curve<curve_t, scalar_t>
    using shaped_curve_t = shaping::input_affine_curve_t<input_scale_t, curve_t>;

    template <typename curve_t>
        requires curves::is_curve<curve_t, scalar_t>
    using result_t = std::expected<shaped_curve_t<curve_t>, error_t>;

    template <typename curve_t>
        requires curves::is_curve<curve_t, scalar_t>
    [[nodiscard]] auto operator()(curve_t curve, common_curve_config_t const& config) const -> result_t<curve_t>
    {
        auto const scale_value = static_cast<scalar_t>(config.scale.input.value());
        if (!std::isfinite(scale_value)) return std::unexpected{error_t::input_scale_not_finite};
        assert(scale_value > scalar_t{0} && "common_input_builder_t: authored input scale must be positive");

        auto scale = input_scale_t::construct(scale_value, scalar_t{0}).value();
        return shaped_curve_t<curve_t>{std::move(scale), std::move(curve)};
    }
};

} // namespace crv::model::construction
