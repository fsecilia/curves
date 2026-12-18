// SPDX-License-Identifier: MIT

/// \file
/// \brief metric used to measure pointwise gain error
/// \copyright Copyright (C) 2026 Frank Secilia
///
/// L_1 is also the final accuracy measure. Sobolev variants add scaling choices and did not improve the resulting
/// curves under that measure.

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>

namespace crv::spline {

/// pointwise L_1 metric
///
/// Finite operands of opposite sign can overflow the subtraction, giving infinity. The result is returned as computed
/// rather than checked here, because the residual estimator that owns the measurement admits it with the sample's
/// coordinates. A NaN operand gives NaN.
struct error_metric_t
{
    template <typename scalar_t>
    static constexpr auto operator()(scalar_t target, scalar_t approximation) noexcept -> scalar_t
    {
        return abs(target - approximation);
    }
};

} // namespace crv::spline
