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
#include <cstddef>
#include <utility>
#include <vector>

namespace crv::shaping {

/// composes a domain warp over a nested curve
template <typename t_transform_t, typename t_nested_curve_t>
    requires curves::is_curve<t_nested_curve_t, typename t_nested_curve_t::scalar_t>
class domain_warp_curve_t
{
public:
    using transform_t = t_transform_t;
    using nested_curve_t = t_nested_curve_t;
    using scalar_t = nested_curve_t::scalar_t;

    constexpr domain_warp_curve_t(transform_t transform, nested_curve_t curve)
        : transform_{std::move(transform)}, curve_{std::move(curve)},
          input_domain_{transform_.preimage(curve_.input_domain())}
    {}

    template <typename input_t> [[nodiscard]] auto operator()(input_t input) const -> input_t
    {
        assert(input_domain_.contains(primal(input)) && "domain_warp_curve_t: input outside domain");
        return transform_.apply(curve_, input);
    }

    [[nodiscard]] constexpr auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
    {
        return input_domain_;
    }

    /// structural warp points plus reachable nested critical-point preimages
    ///
    /// A finite point without a reachable representable preimage is omitted.
    ///
    /// \throws critical_point_exception_t before any preimage search if a structural or nested point is not finite, or
    /// for a nonfinite preimage
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t>
    {
        auto result = transform_.critical_points();
        require_finite_critical_points(result, critical_point_origin_t::structural);
        auto const nested_points = curve_.critical_points();
        require_finite_critical_points(nested_points, critical_point_origin_t::nested);
        result.reserve(result.size() + nested_points.size());

        for (auto index = std::size_t{}; index < nested_points.size(); ++index)
        {
            auto const preimage = transform_.try_preimage_critical_point(nested_points[index]);
            if (!preimage) continue;

            require_finite_critical_point(*preimage, critical_point_origin_t::transformed, index);
            result.push_back(*preimage);
        }
        return result;
    }

private:
    transform_t transform_;
    nested_curve_t curve_;
    curves::input_domain_t<scalar_t> input_domain_;
};

} // namespace crv::shaping
