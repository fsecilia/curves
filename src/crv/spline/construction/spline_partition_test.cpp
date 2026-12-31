// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "spline_partition.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <exception>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using x_t = fixed_t<int64_t, 52>;

auto const x_quantum = from_fixed<scalar_t>(x_t::literal(1));
auto const x_limit
    = std::ldexp(scalar_t{1}, std::numeric_limits<x_t::value_t>::digits - static_cast<int>(x_t::frac_bits));

struct spline_partition_test_t : Test
{
    static constexpr auto domain_end = scalar_t{256};

    static auto fixed(scalar_t value) -> x_t { return to_fixed<x_t>(value); }
    static auto create(std::vector<scalar_t> const& points, scalar_t domain_end) -> std::vector<x_t>
    {
        return create_spline_partition<x_t>(points, domain_end);
    }
};

TEST_F(spline_partition_test_t, no_points_need_no_knots)
{
    EXPECT_TRUE(create({}, domain_end).empty());
}

// none of these is on the fixed grid
TEST_F(spline_partition_test_t, rounds_points_to_nearest_fixed_coordinate)
{
    EXPECT_EQ(create({0.1, 0.2, 0.3}, domain_end), (std::vector<x_t>{fixed(0.1), fixed(0.2), fixed(0.3)}));
}

TEST_F(spline_partition_test_t, keeps_knots_one_quantum_apart)
{
    EXPECT_EQ(create({0.5, 0.5 + x_quantum}, domain_end), (std::vector<x_t>{fixed(0.5), fixed(0.5) + x_t::literal(1)}));
}

// 1/8 is on the fixed grid, and scalars near it resolve 1/4 of a fixed quantum
struct rounding_case_t
{
    char const* name;
    scalar_t domain_end;
    std::vector<scalar_t> points;
    std::vector<x_t> expected;
};

struct spline_partition_rounding_test_t : spline_partition_test_t, WithParamInterface<rounding_case_t>
{};

TEST_P(spline_partition_rounding_test_t, keeps_distinct_knots_inside_fixed_domain)
{
    EXPECT_EQ(create(GetParam().points, GetParam().domain_end), GetParam().expected);
}

auto rounding_cases() -> std::vector<rounding_case_t>
{
    auto const on_grid = scalar_t{1} / 8;
    auto const quarter = x_quantum / 4;
    auto const largest = std::nextafter(x_limit, scalar_t{0});
    auto const fixed = [](scalar_t value) { return to_fixed<x_t>(value); };

    return {
        {"rounds_to_origin", on_grid, {quarter}, {}},
        {"rounds_to_domain_end", on_grid, {on_grid - quarter}, {}},
        {"rounds_together", on_grid, {on_grid / 2, on_grid / 2 + quarter}, {fixed(on_grid / 2)}},
        {"one_quantum_domain", x_quantum, {quarter}, {}},
        {"domain_rounds_up_to_one_quantum", 3 * quarter, {quarter}, {}},
        {"largest_representable_domain", largest, {1}, {fixed(1)}},
        {"domain_rounds_down", on_grid + quarter, {on_grid}, {}},
        {"domain_rounds_up", on_grid + 3 * quarter, {on_grid, on_grid + quarter}, {fixed(on_grid)}},
    };
}
INSTANTIATE_TEST_SUITE_P(
    points, spline_partition_rounding_test_t, ValuesIn(rounding_cases()), test_name_generator_t<rounding_case_t>{});

struct invalid_domain_end_case_t
{
    char const* name;
    scalar_t domain_end;
    fixed_domain_end_error_reason_t reason;
};

constexpr auto scalar_limits = std::numeric_limits<scalar_t>{};

invalid_domain_end_case_t const invalid_domain_end_cases[] = {
    {"nan", scalar_limits.quiet_NaN(), fixed_domain_end_error_reason_t::not_representable},
    {"infinity", scalar_limits.infinity(), fixed_domain_end_error_reason_t::not_representable},
    {"first_above_fixed_range", x_limit, fixed_domain_end_error_reason_t::not_representable},
    {"largest_scalar", scalar_limits.max(), fixed_domain_end_error_reason_t::not_representable},
    {"smallest_positive", scalar_limits.denorm_min(), fixed_domain_end_error_reason_t::rounds_to_zero},
    {"tie_rounding_to_zero", x_quantum / 2, fixed_domain_end_error_reason_t::rounds_to_zero},
};

struct spline_partition_domain_end_test_t : spline_partition_test_t, WithParamInterface<invalid_domain_end_case_t>
{};

TEST_P(spline_partition_domain_end_test_t, rejects_domain_end_without_positive_fixed_value)
{
    EXPECT_THAT([] { static_cast<void>(create({}, GetParam().domain_end)); },
        throws_diagnostic<fixed_domain_end_error_t<scalar_t>>(
            Field(&fixed_domain_end_error_t<scalar_t>::reason, GetParam().reason)));
}

INSTANTIATE_TEST_SUITE_P(domain_ends, spline_partition_domain_end_test_t, ValuesIn(invalid_domain_end_cases),
    test_name_generator_t<invalid_domain_end_case_t>{});

TEST_F(spline_partition_test_t, domain_end_error_describes_itself_through_standard_base)
{
    EXPECT_THAT([] { static_cast<void>(create({}, 1e300)); },
        ThrowsMessage<std::exception>("fixed domain end 1e+300 rejected: not_representable"));
}

static_assert(std::derived_from<fixed_domain_end_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(fixed_domain_end_error_reason_t::not_representable) == "not_representable");
static_assert(error_name(fixed_domain_end_error_reason_t::rounds_to_zero) == "rounds_to_zero");

} // namespace
} // namespace crv::spline
