// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdivision_geometry.hpp"
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

// integer coordinates with a minimum child width of 2, reached at a split of 8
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
    static constexpr auto log2_min_width_ratio = -2;
    using sut_t = subdivision_geometry_classifier_t<x_t, log2_min_width, log2_min_width_ratio>;
    static_assert(sut_t::min_width == x_t{2});

    // proportional and rounded down below the crossover, constant from there up
    static_assert(sut_t{}.min_width_at(x_t{0}) == x_t{0});
    static_assert(sut_t{}.min_width_at(x_t{3}) == x_t{0});
    static_assert(sut_t{}.min_width_at(x_t{4}) == x_t{1});
    static_assert(sut_t{}.min_width_at(x_t{7}) == x_t{1});
    static_assert(sut_t{}.min_width_at(x_t{8}) == x_t{2});
    static_assert(sut_t{}.min_width_at(x_t{9}) == x_t{2});
    static_assert(sut_t{}.min_width_at(x_t{100}) == x_t{2});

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

// above the crossover, where the minimum width is constant
geometry_case_t const constant_minimum_cases[] = {
    {"wide", {x_t{20}, x_t{24}, x_t{28}}, children_meet_min_width},
    {"both_children_at_min_width", {x_t{20}, x_t{22}, x_t{24}}, children_meet_min_width},

    // an odd width is fine when both children meet the minimum
    {"left_at_min_width", {x_t{20}, x_t{22}, x_t{25}}, children_meet_min_width},
    {"right_at_min_width", {x_t{20}, x_t{23}, x_t{25}}, children_meet_min_width},

    // either child alone can fall below the minimum
    {"only_left_below_min_width", {x_t{20}, x_t{21}, x_t{23}}, children_below_min_width},
    {"only_right_below_min_width", {x_t{20}, x_t{22}, x_t{23}}, children_below_min_width},
    {"both_below_min_width", {x_t{20}, x_t{21}, x_t{22}}, children_below_min_width},

    // rounding a midpoint can put it on either endpoint
    {"midpoint_at_left", {x_t{20}, x_t{20}, x_t{21}}, no_interior_midpoint},
    {"midpoint_at_right", {x_t{20}, x_t{21}, x_t{21}}, no_interior_midpoint},

    // a wide nonempty side does not make up for an empty one
    {"wide_with_midpoint_at_left", {x_t{20}, x_t{20}, x_t{28}}, no_interior_midpoint},
    {"wide_with_midpoint_at_right", {x_t{20}, x_t{28}, x_t{28}}, no_interior_midpoint},

    {"midpoint_before_left", {x_t{24}, x_t{20}, x_t{28}}, no_interior_midpoint},
    {"midpoint_after_right", {x_t{20}, x_t{28}, x_t{24}}, no_interior_midpoint},
    {"empty", {x_t{24}, x_t{24}, x_t{24}}, no_interior_midpoint},
};
INSTANTIATE_TEST_SUITE_P(constant_minimum, subdivision_geometry_cases_test_t, ValuesIn(constant_minimum_cases),
    test_name_generator_t<geometry_case_t>{});

// around and below the crossover, where the split sets the minimum width
geometry_case_t const proportional_minimum_cases[] = {
    // the split decides, not the left or right endpoint
    {"split_at_crossover", {x_t{7}, x_t{8}, x_t{9}}, children_below_min_width},
    {"split_below_crossover", {x_t{6}, x_t{7}, x_t{8}}, children_meet_min_width},
    {"split_at_smallest_nonzero_minimum", {x_t{3}, x_t{4}, x_t{5}}, children_meet_min_width},

    // a minimum of zero still needs a midpoint that both children can share
    {"zero_minimum", {x_t{1}, x_t{2}, x_t{3}}, children_meet_min_width},
    {"zero_minimum_with_midpoint_at_left", {x_t{1}, x_t{1}, x_t{2}}, no_interior_midpoint},
    {"zero_minimum_with_midpoint_at_right", {x_t{1}, x_t{2}, x_t{2}}, no_interior_midpoint},

    {"origin_two_wide", {x_t{0}, x_t{1}, x_t{2}}, children_meet_min_width},
    {"origin_three_wide", {x_t{0}, x_t{1}, x_t{3}}, children_meet_min_width},
    {"origin_one_wide", {x_t{0}, x_t{0}, x_t{1}}, no_interior_midpoint},

    // the proportional minimum also applies to each child alone
    {"only_left_below_proportional_minimum", {x_t{7}, x_t{8}, x_t{12}}, children_below_min_width},
    {"only_right_below_proportional_minimum", {x_t{4}, x_t{8}, x_t{9}}, children_below_min_width},
};
INSTANTIATE_TEST_SUITE_P(proportional_minimum, subdivision_geometry_cases_test_t, ValuesIn(proportional_minimum_cases),
    test_name_generator_t<geometry_case_t>{});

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

    static constexpr auto quanta(int64_t count) -> x_t { return x_t::literal(count); }

    static constexpr auto starting_at(x_t left, x_t width) -> subdomain_t
    {
        return {.left_x = left, .midpoint_x = midpoint(left, left + width), .right_x = left + width};
    }

    static constexpr auto split_at(x_t split, x_t child_width) -> subdomain_t
    {
        return starting_at(split - child_width, child_width + child_width);
    }

    static constexpr auto ending_domain(x_t width) -> subdomain_t { return starting_at(domain_end - width, width); }
};

// Base classes are complete here, so their member functions are usable in constant expressions.
struct subdivision_geometry_production_floor_test_t : subdivision_geometry_production_format_test_t
{
    // min(2^-16, split/32), the production minimum, whose terms are equal at 2^-11
    static constexpr auto sut = subdivision_geometry_classifier_t<x_t, -16, -5>{};
    static constexpr auto floor = x_t{1} >> 16;
    static constexpr auto crossover = x_t{1} >> 11;

    // The terms meet without a gap: one quantum below the crossover, rounding down costs exactly one quantum.
    static_assert(sut.min_width_at(crossover) == floor);
    static_assert(sut.min_width_at(crossover - quantum) == floor - quantum);
    static_assert(sut.min_width_at(crossover + quantum) == floor);
    static_assert(sut.min_width_at(crossover >> 1) == floor >> 1);
    static_assert(sut.min_width_at(x_t{1}) == floor);
    static_assert(sut.min_width_at(domain_end) == floor);

    // children exactly at the minimum, and one quantum narrower
    static_assert(sut(split_at(crossover, floor)) == children_meet_min_width);
    static_assert(sut(split_at(crossover, floor - quantum)) == children_below_min_width);
    static_assert(sut(split_at(crossover - quantum, floor - quantum)) == children_meet_min_width);
    static_assert(sut(split_at(crossover - quantum, floor - quanta(2))) == children_below_min_width);
    static_assert(sut(split_at(crossover + quantum, floor)) == children_meet_min_width);
    static_assert(sut(split_at(crossover + quantum, floor - quantum)) == children_below_min_width);
    static_assert(sut(split_at(crossover >> 1, floor >> 1)) == children_meet_min_width);
    static_assert(sut(split_at(crossover >> 1, (floor >> 1) - quantum)) == children_below_min_width);

    // ordinary velocities keep the constant floor
    static_assert(sut(split_at(x_t{1}, floor)) == children_meet_min_width);
    static_assert(sut(split_at(x_t{1}, floor - quantum)) == children_below_min_width);
    static_assert(sut(ending_domain(floor + floor)) == children_meet_min_width);
    static_assert(sut(ending_domain(floor + floor - quantum)) == children_below_min_width);

    // The proportional term rounds down, so it changes only at multiples of 32 quanta.
    static_assert(sut.min_width_at(x_t{0}) == x_t{0});
    static_assert(sut.min_width_at(quanta(31)) == x_t{0});
    static_assert(sut.min_width_at(quanta(32)) == quantum);
    static_assert(sut.min_width_at(quanta(63)) == quantum);
    static_assert(sut.min_width_at(quanta(64)) == quanta(2));

    // one-quantum children are allowed until the minimum reaches two quanta
    static_assert(sut(split_at(quantum, quantum)) == children_meet_min_width);
    static_assert(sut(split_at(quanta(31), quantum)) == children_meet_min_width);
    static_assert(sut(split_at(quanta(32), quantum)) == children_meet_min_width);
    static_assert(sut(split_at(quanta(63), quantum)) == children_meet_min_width);
    static_assert(sut(split_at(quanta(64), quantum)) == children_below_min_width);
    static_assert(sut(split_at(quanta(64), quanta(2))) == children_meet_min_width);

    // Three quanta split unevenly, so a minimum of two quanta rejects the narrower child.
    static_assert(sut(starting_at(quanta(63), quanta(3))) == children_below_min_width);

    // the interval touching the origin can be bisected at every width until it is one quantum wide
    static_assert(sut(starting_at(x_t{0}, domain_end)) == children_meet_min_width);
    static_assert(sut(starting_at(x_t{0}, crossover)) == children_meet_min_width);
    static_assert(sut(starting_at(x_t{0}, floor)) == children_meet_min_width);
    static_assert(sut(starting_at(x_t{0}, quanta(3))) == children_meet_min_width);
    static_assert(sut(starting_at(x_t{0}, quanta(2))) == children_meet_min_width);

    // one quantum has no interior midpoint, whatever the minimum there
    static_assert(sut(starting_at(x_t{0}, quantum)) == no_interior_midpoint);
    static_assert(sut(starting_at(quantum, quantum)) == no_interior_midpoint);
    static_assert(sut(starting_at(crossover - quantum, quantum)) == no_interior_midpoint);
    static_assert(sut(starting_at(crossover, quantum)) == no_interior_midpoint);
    static_assert(sut(ending_domain(quantum)) == no_interior_midpoint);

    // a parent below the floor can still be bisected, which mandatory refinement relies on
    static_assert(sut(starting_at(crossover, quanta(2))) == children_below_min_width);
    static_assert(sut(ending_domain(quanta(2))) == children_below_min_width);

    // At the finest representable floor, every distinct midpoint also meets the minimum width.
    static constexpr auto finest = subdivision_geometry_classifier_t<x_t, -x_t::frac_bits, -5>{};
    static_assert(finest.min_width == quantum);
    static_assert(finest(ending_domain(quanta(2))) == children_meet_min_width);
    static_assert(finest(ending_domain(quantum)) == no_interior_midpoint);
};

} // namespace
} // namespace crv::spline
