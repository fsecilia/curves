// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "node_generator.hpp"
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

// fewest nodes
static_assert(node_generator_t<float_t, 2>{}() == std::array<float_t, 2>{1.0 / 3.0, 2.0 / 3.0});

// odd counts include the center
static_assert(node_generator_t<float_t, 3>{}() == std::array<float_t, 3>{0.25, 0.5, 0.75});

// even counts straddle the center
static_assert(node_generator_t<float_t, 4>{}() == std::array<float_t, 4>{0.2, 0.4, 0.6, 0.8});

// production count
static_assert(node_generator_t<float_t, 9>{}() == std::array<float_t, 9>{0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9});

} // namespace
} // namespace crv::spline
