// SPDX-License-Identifier: MIT

/// \file
/// \brief fixed-point formats that a curve is evaluated in at runtime
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>

namespace crv {

/// pairs the format of a curve's input with the format of its gain
///
/// This is below both the targets and the splines, because each needs part of it and neither depends on the other for
/// it. A target must be accurate from the first positive x that the format can hold. A spline evaluates both.
template <is_fixed t_x_t, is_fixed t_y_t> struct curve_format_t
{
    using x_t = t_x_t;
    using y_t = t_y_t;
};

/// formats of the production runtime
///
/// This is the only place that chooses them. Everything that depends on their resolution derives it from here.
using prod_curve_format_t = curve_format_t<fixed_t<int64_t, 52>, fixed_t<int64_t, 53>>;

} // namespace crv
