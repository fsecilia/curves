// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "default_target_policy.hpp"
#include <crv/curve_format.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/test/test.hpp>

namespace crv::target {
namespace {

using scalar_t = float_t;
using production_t = default_target_policy_t<scalar_t, prod_curve_format_t::x_t>;

// quadrature rejects any other values when it runs
static_assert(production_t::domain_end > 0);
static_assert(production_t::sensitivity_gain_tolerance > scalar_t{0});
static_assert(production_t::sensitivity_depth_limit >= 0);
static_assert(scalar_t{0} < production_t::sensitivity_first_query);
static_assert(production_t::sensitivity_first_query < scalar_t{production_t::domain_end});

template <typename x_t> struct default_target_policy_test_t : Test
{};

// the production format, a coarser one, and the finest that a signed 64-bit value can hold 1 in
using formats_t = Types<prod_curve_format_t::x_t, fixed_t<int64_t, 16>, fixed_t<int64_t, 62>>;
TYPED_TEST_SUITE(default_target_policy_test_t, formats_t);

TYPED_TEST(default_target_policy_test_t, first_query_is_one_quantum_of_input_format)
{
    using x_t = TypeParam;
    using sut_t = default_target_policy_t<scalar_t, x_t>;
    EXPECT_EQ(sut_t::sensitivity_first_query, from_fixed<scalar_t>(x_t::literal(1)));
}

} // namespace
} // namespace crv::target
