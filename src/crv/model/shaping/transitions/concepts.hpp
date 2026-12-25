// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <concepts>

namespace crv::shaping::transitions {

// identifies the required mathematical operations, which may throw
template <typename transition_t, typename scalar_t>
concept is_transition
    = std::floating_point<scalar_t> && requires(transition_t const& transition, scalar_t u, jet_t<scalar_t> jet) {
          { transition.value(u) } -> std::same_as<scalar_t>;
          { transition.derivative(u) } -> std::same_as<scalar_t>;
          { transition.antiderivative(u) } -> std::same_as<scalar_t>;
          { transition.value(jet) } -> std::same_as<jet_t<scalar_t>>;
          { transition.antiderivative(jet) } -> std::same_as<jet_t<scalar_t>>;
      };

/// identifies a transition that supplies log(antiderivative(u)), including where the antiderivative underflows
template <typename transition_t, typename scalar_t>
concept has_log_antiderivative
    = is_transition<transition_t, scalar_t> && requires(transition_t const& transition, jet_t<scalar_t> u) {
          { transition.log_antiderivative(u) } -> std::same_as<jet_t<scalar_t>>;
      };

} // namespace crv::shaping::transitions
