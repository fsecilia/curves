// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <concepts>

namespace crv::quadrature {

/// estimated error of an integrand's mean from 0 to a coordinate
template <std::floating_point scalar_t> struct mean_error_t
{
    scalar_t error;
    scalar_t coordinate;

    constexpr auto operator==(mean_error_t const&) const noexcept -> bool = default;
};

} // namespace crv::quadrature
