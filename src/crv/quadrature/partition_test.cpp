// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "partition.hpp"
#include <crv/test/test.hpp>
#include <array>
#include <forward_list>
#include <list>
#include <string>
#include <vector>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;

static_assert(critical_point_range<std::array<scalar_t, 0>, scalar_t>);
static_assert(critical_point_range<std::vector<scalar_t>, scalar_t>);
static_assert(critical_point_range<std::list<scalar_t>, scalar_t>);
static_assert(critical_point_range<std::vector<int_t>, scalar_t>);

// seeding walks backward
static_assert(!critical_point_range<std::forward_list<scalar_t>, scalar_t>);
static_assert(!critical_point_range<std::vector<std::string>, scalar_t>);
static_assert(!critical_point_range<scalar_t, scalar_t>);

} // namespace
} // namespace crv::quadrature
