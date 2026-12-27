// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <concepts>
#include <optional>

namespace crv::quadrature {

/// adaptive quadrature construction receipt
///
/// This type contains error metrics describing the quality of the integral approximation.
template <std::floating_point t_scalar_t> struct adaptive_integration_receipt_t
{
    using scalar_t = t_scalar_t;

    scalar_t requested_tolerance;
    scalar_t achieved_error;
    scalar_t max_error;
    int_t segment_count;
    bool refinement_limited = false;

    /// largest error that limited intervals are estimated to add to a mean; present only if any interval is limited
    ///
    /// The achieved error is a total area, so it cannot show this. A mean divides by its coordinate, which magnifies a
    /// small area error near 0.
    ///
    /// This is an estimate, not a bound. It adds up the measured disagreements of the intervals that stopped early, and
    /// those can understate the true error of an unresolved shape.
    std::optional<mean_error_t<scalar_t>> limited_mean_error{};

    constexpr auto operator==(adaptive_integration_receipt_t const&) const noexcept -> bool = default;
};

} // namespace crv::quadrature
