// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdivision_geometry.hpp"
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

// integer coordinates with a minimum child width of 2
struct subdivision_geometry_test_t : Test
{
    using x_t = fixed_t<int_t, 0>;

    struct subdomain_t
    {
        x_t left_x;
        x_t midpoint_x;
        x_t right_x;
    };

    static constexpr auto log2_min_width = 1;
    using sut_t = subdivision_geometry_classifier_t<x_t, log2_min_width>;
    static_assert(sut_t::min_width == x_t{2});

    sut_t const sut{};
};

struct geometry_case_t
{
    char const* name;
    subdivision_geometry_test_t::subdomain_t subdomain;
    subdivision_geometry_t expected;
};

struct subdivision_geometry_cases_test_t : subdivision_geometry_test_t, WithParamInterface<geometry_case_t>
{};

TEST_P(subdivision_geometry_cases_test_t, classifies)
{
    EXPECT_EQ(sut(GetParam().subdomain), GetParam().expected);
}

using x_t = subdivision_geometry_test_t::x_t;
using enum subdivision_geometry_t;

geometry_case_t const geometry_cases[] = {
    {"wide", {x_t{0}, x_t{4}, x_t{8}}, children_meet_min_width},
    {"both_children_at_min_width", {x_t{0}, x_t{2}, x_t{4}}, children_meet_min_width},

    // an odd width is fine when both children meet the minimum
    {"left_at_min_width", {x_t{0}, x_t{2}, x_t{5}}, children_meet_min_width},
    {"right_at_min_width", {x_t{0}, x_t{3}, x_t{5}}, children_meet_min_width},

    // either child alone can fall below the minimum
    {"only_left_below_min_width", {x_t{0}, x_t{1}, x_t{3}}, children_below_min_width},
    {"only_right_below_min_width", {x_t{0}, x_t{2}, x_t{3}}, children_below_min_width},
    {"both_below_min_width", {x_t{0}, x_t{1}, x_t{2}}, children_below_min_width},

    // rounding a midpoint can put it on either endpoint
    {"midpoint_at_left", {x_t{0}, x_t{0}, x_t{1}}, no_interior_midpoint},
    {"midpoint_at_right", {x_t{0}, x_t{1}, x_t{1}}, no_interior_midpoint},

    // a wide nonempty side does not make up for an empty one
    {"wide_with_midpoint_at_left", {x_t{0}, x_t{0}, x_t{8}}, no_interior_midpoint},
    {"wide_with_midpoint_at_right", {x_t{0}, x_t{8}, x_t{8}}, no_interior_midpoint},

    {"midpoint_before_left", {x_t{4}, x_t{0}, x_t{8}}, no_interior_midpoint},
    {"midpoint_after_right", {x_t{0}, x_t{8}, x_t{4}}, no_interior_midpoint},
    {"empty", {x_t{4}, x_t{4}, x_t{4}}, no_interior_midpoint},

    // widths do not depend on where the subdomain lies
    {"spans_origin_at_min_width", {x_t{-2}, x_t{0}, x_t{2}}, children_meet_min_width},
    {"spans_origin_below_min_width", {x_t{-1}, x_t{0}, x_t{1}}, children_below_min_width},
};
INSTANTIATE_TEST_SUITE_P(
    cases, subdivision_geometry_cases_test_t, ValuesIn(geometry_cases), test_name_generator_t<geometry_case_t>{});

// the production fixed format, with midpoints rounded as the subdomain factory and the bisector round them
struct subdivision_geometry_production_format_test_t : Test
{
    using x_t = fixed_t<int64_t, 52>;

    struct subdomain_t
    {
        x_t left_x;
        x_t midpoint_x;
        x_t right_x;
    };

    static constexpr auto quantum = x_t::literal(1);
    static constexpr auto domain_end = x_t{256};

    static constexpr auto starting_at(x_t left, x_t width) -> subdomain_t
    {
        return {.left_x = left, .midpoint_x = midpoint(left, left + width), .right_x = left + width};
    }

    static constexpr auto ending_domain(x_t width) -> subdomain_t { return starting_at(domain_end - width, width); }
};

// Base classes are complete here, so their member functions are usable in constant expressions.
struct subdivision_geometry_production_floor_test_t : subdivision_geometry_production_format_test_t
{
    // 2^-10, the production floor
    static constexpr auto current = subdivision_geometry_classifier_t<x_t, -10>{};
    static constexpr auto current_parent = x_t{1} >> 9;
    static_assert(current(starting_at(x_t{0}, current_parent)) == children_meet_min_width);
    static_assert(current(ending_domain(current_parent)) == children_meet_min_width);
    static_assert(current(starting_at(x_t{0}, current_parent - quantum)) == children_below_min_width);
    static_assert(current(ending_domain(current_parent - quantum)) == children_below_min_width);

    // 2^-16, the anticipated floor
    static constexpr auto prospective = subdivision_geometry_classifier_t<x_t, -16>{};
    static constexpr auto prospective_parent = x_t{1} >> 15;
    static_assert(prospective(starting_at(x_t{0}, current_parent - quantum)) == children_meet_min_width);
    static_assert(prospective(ending_domain(prospective_parent)) == children_meet_min_width);
    static_assert(prospective(ending_domain(prospective_parent - quantum)) == children_below_min_width);

    // a parent below any floor can still be bisected until it is one quantum wide
    static_assert(current(starting_at(x_t{0}, quantum + quantum)) == children_below_min_width);
    static_assert(current(ending_domain(quantum + quantum)) == children_below_min_width);
    static_assert(current(starting_at(x_t{0}, quantum)) == no_interior_midpoint);
    static_assert(current(ending_domain(quantum)) == no_interior_midpoint);

    // Three quanta split unevenly, so a floor of two quanta rejects the narrower child.
    static constexpr auto two_quanta = subdivision_geometry_classifier_t<x_t, -51>{};
    static_assert(two_quanta.min_width == quantum + quantum);
    static_assert(two_quanta(starting_at(domain_end, x_t::literal(3))) == children_below_min_width);
    static_assert(two_quanta(starting_at(domain_end, x_t::literal(4))) == children_meet_min_width);

    // At the finest representable floor, every distinct midpoint also meets the minimum width.
    static constexpr auto finest = subdivision_geometry_classifier_t<x_t, -x_t::frac_bits>{};
    static_assert(finest.min_width == quantum);
    static_assert(finest(ending_domain(quantum + quantum)) == children_meet_min_width);
    static_assert(finest(ending_domain(quantum)) == no_interior_midpoint);
};

} // namespace
} // namespace crv::spline
