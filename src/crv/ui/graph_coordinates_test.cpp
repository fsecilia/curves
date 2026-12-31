// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_coordinates.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::ui {
namespace {

struct graph_coordinates_test_t : Test
{
    using scalar_t = float_t;
    using range_t = graph_range_t<scalar_t>;
    using domain_t = graph_domain_t<scalar_t>;
    using coordinates_t = std::vector<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    static constexpr auto domain = domain_t{.first_query = 0, .end = 10};

    // never valid, so it shows whether old contents survive
    coordinates_t coordinates{-1.0};
};

//
// coordinates
//

struct coordinates_case_t
{
    char const* name;
    graph_coordinates_test_t::range_t range;
    graph_coordinates_test_t::coordinates_t expected;
    graph_coordinates_test_t::domain_t domain = graph_coordinates_test_t::domain;
};

struct graph_coordinates_valid_test_t : graph_coordinates_test_t, WithParamInterface<coordinates_case_t>
{};

TEST_P(graph_coordinates_valid_test_t, are_visible_and_assessed)
{
    ASSERT_TRUE(create_graph_coordinates(GetParam().range, GetParam().domain, coordinates));
    EXPECT_EQ(coordinates, GetParam().expected);
}

constexpr auto far = 1e300;
coordinates_case_t const coordinates_cases[] = {
    // inside the domain
    {"at_origin", {0, 3, 3}, {0, 0.5, 1.5, 2.5}},
    {"panned_right", {2, 2, 2}, {1.5, 2.5, 3.5}},
    {"panned_right_by_part_of_a_step", {2.25, 2, 2}, {1.5, 2.5, 3.5}},
    {"coarser", {0, 6, 2}, {0, 1.5, 4.5}},
    {"one_sample", {4, 2, 1}, {3, 5}},

    // the origin replaces a negative sample
    {"left_edge_within_half_a_step_of_origin", {0.25, 2, 2}, {0, 0.5, 1.5}},
    {"left_edge_half_a_step_from_origin", {0.5, 2, 2}, {0.5, 1.5}},

    // crossing an end of the domain
    {"across_origin", {-2, 3, 3}, {0, 0.5}},
    {"up_to_domain_end", {8, 2, 2}, {7.5, 8.5, 9.5, 10}},
    {"across_domain_end", {8, 4, 4}, {7.5, 8.5, 9.5, 10}},
    {"across_domain_end_at_a_sample", {8, 4, 4}, {7.5, 8.5, 9.5}, {.first_query = 0, .end = 9.5}},
    {"across_domain_end_between_samples", {8, 4, 4}, {7.5, 8.5, 9.5, 9.75}, {.first_query = 0, .end = 9.75}},
    {"across_whole_domain", {-10, 30, 6}, {0, 2.5, 7.5, 10}},
    {"far_across_whole_domain", {-far, 2 * far, 4}, {0, 10}},

    // touching the domain at one point
    {"right_edge_at_origin", {-3, 3, 3}, {0}},
    {"left_edge_at_domain_end", {10, 3, 3}, {9.5, 10}},

    // outside the domain
    {"before_domain", {-5, 3, 3}, {}},
    {"after_domain", {11, 3, 3}, {}},
    {"far_before_domain", {-far, 3, 3}, {}},
    {"far_after_domain", {far, 3, 3}, {}},
    {"at_largest_scalar", {std::numeric_limits<float_t>::max(), 3, 3}, {}},

    // unassessed coordinates
    {"leaves_out_samples_before_first_query", {0, 4, 4}, {0, 2.5, 3.5}, {.first_query = 2, .end = 10}},
    {"keeps_sample_at_first_query", {0, 4, 4}, {0, 1.5, 2.5, 3.5}, {.first_query = 1.5, .end = 10}},
    {"only_unassessed_coordinates_in_view", {0.5, 1, 2}, {}, {.first_query = 2, .end = 10}},
};
INSTANTIATE_TEST_SUITE_P(
    ranges, graph_coordinates_valid_test_t, ValuesIn(coordinates_cases), test_name_generator_t<coordinates_case_t>{});

//
// invalid ranges
//

struct invalid_range_case_t
{
    char const* name;
    graph_coordinates_test_t::range_t range;
};

struct graph_coordinates_invalid_test_t : graph_coordinates_test_t, WithParamInterface<invalid_range_case_t>
{};

TEST_P(graph_coordinates_invalid_test_t, range_has_no_coordinates)
{
    EXPECT_FALSE(create_graph_coordinates(GetParam().range, domain, coordinates));
    EXPECT_THAT(coordinates, IsEmpty());
}

using limits_t = graph_coordinates_test_t::limits_t;
invalid_range_case_t const invalid_range_cases[] = {
    {"zero_count", {0, 3, 0}},
    {"negative_count", {0, 3, -1}},
    {"zero_width", {0, 0, 3}},
    {"negative_width", {0, -3, 3}},
    {"nan_left", {limits_t::quiet_NaN(), 3, 3}},
    {"infinite_left", {-limits_t::infinity(), 3, 3}},
    {"nan_width", {0, limits_t::quiet_NaN(), 3}},
    {"infinite_width", {0, limits_t::infinity(), 3}},
    {"overflowed_right", {limits_t::max(), limits_t::max(), 3}},
    {"underflowed_step", {0, limits_t::denorm_min(), 3}},
    {"underflowed_half_step", {0, limits_t::denorm_min(), 1}},

    // samples inside the domain that cannot be counted, or that round to the same coordinate
    {"unrepresentable_index", {8, 3e-20, 3}},
    {"repeated_coordinate", {8, 3e-16, 3}},
};
INSTANTIATE_TEST_SUITE_P(ranges, graph_coordinates_invalid_test_t, ValuesIn(invalid_range_cases),
    test_name_generator_t<invalid_range_case_t>{});

//
// allocation
//

TEST_F(graph_coordinates_test_t, retains_allocation)
{
    ASSERT_TRUE(create_graph_coordinates<scalar_t>({0, 3, 3}, domain, coordinates));
    auto const* const data = coordinates.data();

    ASSERT_TRUE(create_graph_coordinates<scalar_t>({0, 2, 2}, domain, coordinates));

    EXPECT_EQ(coordinates.data(), data);
}

} // namespace
} // namespace crv::ui
