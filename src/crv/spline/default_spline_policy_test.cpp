// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "default_spline_policy.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

namespace production_policy_tests {

using policy_t = default_spline_policy_t<float_t, prod_pipeline_config_t>;
constexpr auto final_layout = policy_t::segment_layout.final;

static_assert(std::same_as<decltype(policy_t::interval_factory_t::validate_segment), policy_t::segment_validator_t>);

static_assert(policy_t::domain_end == policy_t::target_policy_t::domain_end);
static_assert(policy_t::domain_end_fixed == policy_t::x_t{policy_t::domain_end});

// optional refinement stops at 2^-16, or at 1/32 of the split below 2^-11
using geometry_classifier_t = policy_t::subdivision_geometry_classifier_t;
constexpr auto min_width_crossover = policy_t::x_t{1} >> 11;
static_assert(geometry_classifier_t::min_width == policy_t::x_t{1} >> 16);
static_assert(geometry_classifier_t{}.min_width_at(policy_t::domain_end_fixed) == geometry_classifier_t::min_width);
static_assert(geometry_classifier_t{}.min_width_at(min_width_crossover) == geometry_classifier_t::min_width);
static_assert(geometry_classifier_t{}.min_width_at(min_width_crossover >> 1) == geometry_classifier_t::min_width >> 1);

struct default_spline_policy_test_t : Test
{};

TEST_F(default_spline_policy_test_t, target_is_usable_from_exactly_one_quantum)
{
    EXPECT_EQ(
        policy_t::target_policy_t::sensitivity_first_query, from_fixed<policy_t::scalar_t>(policy_t::x_t::literal(1)));
}

struct segment_storage_layout_test_t : Test
{
    policy_t::spline_t spline{};
};

TEST_F(segment_storage_layout_test_t, fixed_y_limit_matches_tangent_conversion)
{
    EXPECT_EQ(policy_t::y_limit_fixed, to_fixed<policy_t::y_t>(policy_t::y_limit));
}

TEST_F(segment_storage_layout_test_t, packs_two_segments_per_cache_line)
{
    auto const base = reinterpret_cast<std::uintptr_t>(spline.segments.data());
    auto const first = reinterpret_cast<std::uintptr_t>(&spline.segments[0]);
    auto const second = reinterpret_cast<std::uintptr_t>(&spline.segments[1]);
    auto const third = reinterpret_cast<std::uintptr_t>(&spline.segments[2]);

    EXPECT_EQ(base % 64, 0);
    EXPECT_EQ(second - first, 32);
    EXPECT_EQ(third - first, 64);
}

// final shift [-64, 63] is the negation of aligned exponent [-63, 64].
static_assert(final_layout.min_shift() == -64);
static_assert(final_layout.max_shift() == 63);
static_assert(final_layout.min_exponent() == -63);
static_assert(final_layout.max_exponent() == 64);

} // namespace production_policy_tests

} // namespace
} // namespace crv::spline
