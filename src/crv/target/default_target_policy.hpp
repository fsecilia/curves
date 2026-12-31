// SPDX-License-Identifier: MIT

/// \file
/// \brief domain and accuracy of production mathematical targets
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <concepts>

namespace crv::target {

/// tunable, discretionary values for targets
template <std::floating_point t_scalar_t, is_fixed t_x_t> struct default_target_policy_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;

    /// targets are built over [0, domain_end]
    static constexpr auto domain_end = int_t{256};

    /// largest gain error to publish without a warning
    ///
    /// This is a tuning parameter, and its value is provisional. It was chosen for a much earlier spline fitting a
    /// single curve, and has not been tuned since. Expect it to change. Nothing else may assume or repeat its value.
    /// Use this constant, or a multiple of it, for anything meant to follow it.
    static constexpr auto gain_tolerance = scalar_t{2e-6};

    /// gain error that quadrature refines toward, which is also provisional
    ///
    /// It is far enough below the published tolerance that a consumer has an accurate target to work from.
    static constexpr auto sensitivity_gain_tolerance = scalar_t{1e-10};
    static_assert(sensitivity_gain_tolerance < gain_tolerance);

    static constexpr auto sensitivity_depth_limit = int_t{64};

    /// smallest positive coordinate at which a sensitivity target can be used
    ///
    /// Quadrature stops refining toward the origin once it can no longer matter from here on. This is one quantum of
    /// x_t, so nothing at runtime can ask for less.
    ///
    /// It is from_fixed(x_t::literal(1)), which is not a constant expression. The storage of 1 counts the quanta in it.
    static constexpr auto sensitivity_first_query = scalar_t{1} / static_cast<scalar_t>(x_t{1}.value);
};

} // namespace crv::target
