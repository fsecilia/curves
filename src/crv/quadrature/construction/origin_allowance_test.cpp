// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "origin_allowance.hpp"
#include <crv/lib.hpp>
#include <crv/test/test.hpp>
#include <limits>

namespace crv::quadrature::construction {
namespace {

using scalar_t = float_t;
using sut_t = origin_allowance_t<scalar_t>;
using limits_t = std::numeric_limits<scalar_t>;

// --------------------------------------------------------------------------------------------------------------------
// no first query
// --------------------------------------------------------------------------------------------------------------------

constexpr auto unknown = sut_t{};

static_assert(unknown.tolerance_scale(0, 0x1p-80) == 1);
static_assert(unknown.tolerance_scale(1, 2) == 1);
static_assert(unknown.mean_divisor(0, 0x1p-80) == 0x1p-80);
static_assert(unknown.mean_divisor(1, 2) == 2);
static_assert(!unknown.extends_depth(0));

// --------------------------------------------------------------------------------------------------------------------
// known first query
// --------------------------------------------------------------------------------------------------------------------

constexpr auto sut = sut_t{.first_query = 8};

// touches 0, at and around half the first query
static_assert(sut.tolerance_scale(0, 16) == 1);
static_assert(sut.tolerance_scale(0, 4) == 1);
static_assert(sut.tolerance_scale(0, 2) == 2);
static_assert(sut.tolerance_scale(0, 0x1p-80) == 0x1p82);
static_assert(sut.mean_divisor(0, 16) == 16);
static_assert(sut.mean_divisor(0, 4) == 4);
static_assert(sut.mean_divisor(0, 2) == 4);

// starts before the first query, whether or not it ends before it
static_assert(sut.tolerance_scale(2, 4) == 0.5);
static_assert(sut.tolerance_scale(4, 256) == 0.5);
static_assert(sut.mean_divisor(2, 4) == 2);
static_assert(sut.mean_divisor(4, 256) == 128);

// starts at or after the first query
static_assert(sut.tolerance_scale(8, 16) == 1);
static_assert(sut.mean_divisor(8, 16) == 16);

// every interval that starts before the first query uses the extended depth
static_assert(sut.extends_depth(0));
static_assert(sut.extends_depth(limits_t::denorm_min()));
static_assert(sut.extends_depth(7));
static_assert(!sut.extends_depth(8));

// the ratio stays finite, since an infinite tolerance would accept anything
static_assert(sut.tolerance_scale(0, 0x1p-1000) == 0x1p1002);

TEST(quadrature_origin_allowance_test, tolerance_scale_of_smallest_interval_is_finite)
{
    EXPECT_EQ(sut.tolerance_scale(0, limits_t::denorm_min()), limits_t::max());
}

// --------------------------------------------------------------------------------------------------------------------
// total allowance
//
// Repeatedly halving the interval that touches 0 gives the boundaries where a mean can be queried. At each of them from
// the first query on, the allowances up to that point must not exceed the ordinary total. Powers of 2 are exact.
// --------------------------------------------------------------------------------------------------------------------

constexpr auto total_allowance(sut_t const& sut, scalar_t onset_width, scalar_t boundary) -> scalar_t
{
    auto total = onset_width * sut.tolerance_scale(0, onset_width);
    for (auto left = onset_width; left < boundary; left *= 2) total += left * sut.tolerance_scale(left, 2 * left);
    return total;
}

constexpr auto preserves_total(scalar_t first_query, scalar_t onset_width) -> bool
{
    for (auto boundary = onset_width; boundary <= 256; boundary *= 2)
    {
        if (first_query <= boundary && total_allowance({.first_query = first_query}, onset_width, boundary) > boundary)
        {
            return false;
        }
    }
    return true;
}

// the first query falls on a boundary
static_assert(preserves_total(8, 256));
static_assert(preserves_total(8, 8));
static_assert(preserves_total(8, 4));
static_assert(preserves_total(8, 2));
static_assert(preserves_total(8, 0x1p-30));

// it falls between boundaries, so the interval containing it is discounted in full
static_assert(preserves_total(9, 0x1p-30));
static_assert(preserves_total(12, 0x1p-30));
static_assert(preserves_total(15.5, 0x1p-30));
static_assert(preserves_total(0x1p-52, 0x1p-90));

// the discount is needed, since the origin's share alone would exceed the total at the first query
static_assert(total_allowance(sut, 0x1p-30, 8) <= 8);
static_assert(sut.tolerance_scale(0, 0x1p-30) * 0x1p-30 + (8 - 0x1p-30) > 8);

// before the first query, the total is exceeded, which is why such queries are not supported
static_assert(total_allowance(sut, 0x1p-30, 2) > 2);

} // namespace
} // namespace crv::quadrature::construction
