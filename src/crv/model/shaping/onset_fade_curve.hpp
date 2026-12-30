// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/concepts.hpp>
#include <crv/curves/domain.hpp>
#include <crv/math/scalar_traits.hpp>
#include <crv/model/shaping/critical_point_error.hpp>
#include <cassert>
#include <utility>
#include <vector>

namespace crv::shaping {

/// composes an onset fade over a nested curve
///
/// The fade measures distance from the offset, so it belongs outside the domain warp, where the input is still the
/// physical one.
template <typename t_transform_t, typename t_nested_curve_t>
    requires curves::is_curve<t_nested_curve_t, typename t_nested_curve_t::scalar_t>
class onset_fade_curve_t
{
public:
    using transform_t = t_transform_t;
    using nested_curve_t = t_nested_curve_t;
    using scalar_t = nested_curve_t::scalar_t;

    constexpr onset_fade_curve_t(transform_t transform, nested_curve_t curve) noexcept
        : transform_{std::move(transform)}, curve_{std::move(curve)}
    {}

    template <typename input_t> [[nodiscard]] auto operator()(input_t input) const -> input_t
    {
        assert(curve_.input_domain().contains(primal(input)) && "onset_fade_curve_t: input outside domain");
        return transform_.apply(curve_, input);
    }

    /// the fade leaves the nested input domain unchanged
    [[nodiscard]] auto input_domain() const -> curves::input_domain_t<scalar_t> { return curve_.input_domain(); }

    /// structural fade points, then every nested critical point
    ///
    /// The fade scales the curve but does not smooth it, so a nested feature inside the support is still there. Points
    /// may coincide or lie arbitrarily close together. Consumers that cannot use such points must admit their own.
    ///
    /// \throws critical_point_exception_t if a structural or nested point is not finite
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t>
    {
        auto result = transform_.critical_points();
        require_finite_critical_points(result, critical_point_origin_t::structural);
        auto const nested_points = curve_.critical_points();
        require_finite_critical_points(nested_points, critical_point_origin_t::nested);
        result.insert(result.end(), nested_points.begin(), nested_points.end());
        return result;
    }

private:
    transform_t transform_;
    nested_curve_t curve_;
};

} // namespace crv::shaping
