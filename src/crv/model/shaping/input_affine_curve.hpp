// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/concepts.hpp>
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/scalar_traits.hpp>
#include <crv/model/shaping/critical_point_error.hpp>
#include <cassert>
#include <cstddef>
#include <utility>
#include <vector>

namespace crv::shaping {

/// composes an input transform over a curve
template <typename t_transform_t, typename t_nested_curve_t>
    requires curves::is_curve<t_nested_curve_t, typename t_nested_curve_t::scalar_t>
class input_affine_curve_t
{
public:
    using transform_t = t_transform_t;
    using nested_curve_t = t_nested_curve_t;
    using scalar_t = nested_curve_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;

    constexpr input_affine_curve_t(transform_t transform, nested_curve_t curve)
        : transform_{std::move(transform)}, curve_{std::move(curve)},
          input_domain_{transform_.preimage(curve_.input_domain())}
    {}

    template <typename input_t> [[nodiscard]] auto operator()(input_t input) const -> input_t
    {
        assert(input_domain_.contains(primal(input)) && "input_affine_curve_t: input outside domain");
        return curve_(transform_.apply(input));
    }

    /// evaluates from log(x); a jet carries log(x) and d(log x)
    [[nodiscard]] auto evaluate_log(scalar_t log_input) const -> scalar_t
        requires curves::is_log_native_curve<nested_curve_t, scalar_t>
    {
        return curve_.evaluate_log(primal(transform_.apply_log(jet_t{log_input})));
    }

    [[nodiscard]] auto evaluate_log(jet_t log_input) const -> jet_t
        requires curves::is_log_native_curve<nested_curve_t, scalar_t>
    {
        return curve_.evaluate_log(transform_.apply_log(log_input));
    }

    [[nodiscard]] constexpr auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
    {
        return input_domain_;
    }

    /// nested critical points inverse-transformed into this curve's input coordinate
    ///
    /// A finite point without a representable inverse is omitted.
    ///
    /// \throws critical_point_exception_t before any inverse if a nested point is not finite, or for a nonfinite
    /// inverse
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t>
    {
        auto const nested_points = curve_.critical_points();
        require_finite_critical_points(nested_points, critical_point_origin_t::nested);

        auto result = std::vector<scalar_t>{};
        result.reserve(nested_points.size());
        for (auto index = std::size_t{}; index < nested_points.size(); ++index)
        {
            auto const transformed = transform_.try_inverse(nested_points[index]);
            if (!transformed) continue;

            require_finite_critical_point(*transformed, critical_point_origin_t::transformed, index);
            result.push_back(*transformed);
        }
        return result;
    }

private:
    transform_t transform_;
    nested_curve_t curve_;
    curves::input_domain_t<scalar_t> input_domain_;
};

} // namespace crv::shaping
