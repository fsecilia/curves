// SPDX-License-Identifier: MIT

/// \file
/// \brief sampling-geometry classification tests shared by every supported scalar type
///
/// Each test target instantiates this suite for the scalar types it supports. The float128 target instantiates it
/// separately because float128 support is optional.
///
/// The classification is checked against coordinates recorded from the rule's own operations, not against a second copy
/// of the node formula. Step counts that appear here are observations of where the transition lies for particular
/// intervals; the classification itself never uses a width threshold.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/test/test.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::quadrature::rules {
namespace {

template <typename t_scalar_t> struct quadrature_rule_resolution_test_t : Test
{
    using scalar_t = t_scalar_t;
    using limits_t = std::numeric_limits<scalar_t>;
    using rule_t = gauss_kronrod_t<scalar_t>;
    using samples_t = std::vector<scalar_t>;

    static constexpr auto k15_sample_count = std::size_t{15};
    static constexpr auto max_value = limits_t::max();
    static constexpr auto inf_value = limits_t::infinity();
    static constexpr auto denorm_value = limits_t::denorm_min();

    // first resolved width, in steps below the upper bound, of an interval whose upper bound lies above 2
    struct straddle_case_t
    {
        int_t steps_above_two;
        int_t first_resolved_width;
    };

    // Observed for float32, float64, and float128 alike. Once the upper bound is far enough above 2, the interval
    // behaves like one inside a single binade.
    static constexpr auto straddle_cases = std::to_array<straddle_case_t>({
        {1, 234},
        {2, 233},
        {8, 227},
        {40, 195},
        {58, 177},
        {59, 176},
        {60, 175},
        {117, 118},
    });

    rule_t sut;

    // moves by a number of representable values, toward negative infinity when negative
    static auto step(scalar_t x, int_t count) -> scalar_t
    {
        for (; count > 0; --count) x = std::nextafter(x, inf_value);
        for (; count < 0; ++count) x = std::nextafter(x, -inf_value);
        return x;
    }

    // gathers the coordinates one operation passes to the integrand; an operation that rejects the interval samples
    // nothing
    auto samples(rule_operation_t operation, scalar_t left, scalar_t right) const -> samples_t
    {
        auto result = samples_t{};
        auto const record = [&](scalar_t x) {
            result.push_back(x);
            return scalar_t{1};
        };

        try
        {
            switch (operation)
            {
                case rule_operation_t::estimate: static_cast<void>(sut.estimate(left, right, record)); break;
                case rule_operation_t::integrate: static_cast<void>(sut.integrate(left, right, record)); break;
                case rule_operation_t::average: static_cast<void>(sut.average(left, right, record)); break;
            }
        }
        catch (rule_exception_t<scalar_t> const&)
        {
            result.clear();
        }

        return result;
    }

    // tests whether recorded coordinates are 15 distinct values strictly inside the interval
    //
    // Each node's offset grows with its distance from the midpoint, and rounding is monotonic, so distinct interior
    // samples are also in design order unless a node crosses the midpoint. resolves() checks that order explicitly.
    static auto recorded_resolution(samples_t samples, scalar_t left, scalar_t right) -> bool
    {
        if (samples.size() != k15_sample_count) return false;

        std::ranges::sort(samples);
        auto const low = std::min(left, right);
        auto const high = std::max(left, right);
        auto const interior = low < samples.front() && samples.back() < high;
        auto const distinct = std::ranges::adjacent_find(samples) == samples.end();
        return interior && distinct;
    }

    // tests whether every operation's recorded geometry matches the classification
    auto agrees_with_recorded_samples(scalar_t left, scalar_t right) const -> bool
    {
        auto const classified = sut.resolves(left, right);
        auto const operations = {rule_operation_t::estimate, rule_operation_t::integrate, rule_operation_t::average};
        return std::ranges::all_of(operations, [&](rule_operation_t operation) {
            return recorded_resolution(samples(operation, left, right), left, right) == classified;
        });
    }

    // counts changes of classification as the lower bound walks away from a fixed upper bound
    auto transitions_below(scalar_t right, int_t max_width) const -> int_t
    {
        auto result = int_t{0};
        auto previous = false;
        for (auto width = int_t{1}; width <= max_width; ++width)
        {
            auto const current = sut.resolves(step(right, -width), right);
            if (current != previous) ++result;
            previous = current;
        }
        return result;
    }

    // tests every width up to a limit against recorded geometry, with the lower bound walking down from right
    auto agrees_at_every_width_below(scalar_t right, int_t max_width) const -> bool
    {
        for (auto width = int_t{1}; width <= max_width; ++width)
        {
            auto const left = step(right, -width);
            if (!agrees_with_recorded_samples(left, right) || !agrees_with_recorded_samples(right, left)) return false;
        }
        return true;
    }
};
TYPED_TEST_SUITE_P(quadrature_rule_resolution_test_t);

// --------------------------------------------------------------------------------------------------------------------
// degenerate intervals
// --------------------------------------------------------------------------------------------------------------------

TYPED_TEST_P(quadrature_rule_resolution_test_t, zero_width_is_unresolved)
{
    using scalar_t = TypeParam;
    EXPECT_FALSE(this->sut.resolves(scalar_t{3}, scalar_t{3}));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, infinite_bound_is_unresolved)
{
    using scalar_t = TypeParam;
    EXPECT_FALSE(this->sut.resolves(scalar_t{0}, this->inf_value));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, negative_infinite_bound_is_unresolved)
{
    using scalar_t = TypeParam;
    EXPECT_FALSE(this->sut.resolves(-this->inf_value, scalar_t{0}));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, nan_bound_is_unresolved)
{
    using scalar_t = TypeParam;
    EXPECT_FALSE(this->sut.resolves(scalar_t{0}, std::numeric_limits<scalar_t>::quiet_NaN()));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, overflowing_width_is_unresolved)
{
    EXPECT_FALSE(this->sut.resolves(-this->max_value, this->max_value));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, collapsed_half_width_is_unresolved)
{
    using scalar_t = TypeParam;
    EXPECT_FALSE(this->sut.resolves(scalar_t{0}, this->denorm_value));
}

// --------------------------------------------------------------------------------------------------------------------
// ordinary intervals
// --------------------------------------------------------------------------------------------------------------------

TYPED_TEST_P(quadrature_rule_resolution_test_t, ordinary_interval_is_resolved)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->sut.resolves(scalar_t{0}, scalar_t{1}));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, reversed_ordinary_interval_is_resolved)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->sut.resolves(scalar_t{1}, scalar_t{0}));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, negative_interval_is_resolved)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->sut.resolves(scalar_t{-3}, scalar_t{-1}));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, nearly_widest_interval_is_resolved)
{
    EXPECT_TRUE(this->sut.resolves(-this->max_value / 2, this->max_value / 2));
}

// estimate(), integrate(), and average() share their coordinates, so they share one classification
TYPED_TEST_P(quadrature_rule_resolution_test_t, operations_sample_identical_coordinates)
{
    using scalar_t = TypeParam;
    auto const left = scalar_t{3};
    auto const right = this->step(left, 100);
    auto sorted = [&](rule_operation_t operation) -> std::vector<scalar_t> {
        auto result = this->samples(operation, left, right);
        std::ranges::sort(result);
        return result;
    };
    auto const integrated = sorted(rule_operation_t::integrate);

    EXPECT_THAT((std::vector{sorted(rule_operation_t::estimate), sorted(rule_operation_t::average)}),
        Each(ElementsAreArray(integrated)));
}

// --------------------------------------------------------------------------------------------------------------------
// agreement with recorded coordinates
//
// These walk every width up to a limit because the transition is a property of the coordinates, not a known width.
// --------------------------------------------------------------------------------------------------------------------

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_within_binade)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->agrees_at_every_width_below(scalar_t{3.5}, 256));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_across_binade)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->agrees_at_every_width_below(this->step(scalar_t{2}, 1), 256));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_below_zero)
{
    using scalar_t = TypeParam;
    EXPECT_TRUE(this->agrees_at_every_width_below(-this->step(scalar_t{2}, -40), 256));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_among_subnormals)
{
    EXPECT_TRUE(this->agrees_at_every_width_below(this->denorm_value * 256, 256));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_across_smallest_normal)
{
    EXPECT_TRUE(this->agrees_at_every_width_below(this->step(std::numeric_limits<TypeParam>::min(), 100), 256));
}

TYPED_TEST_P(quadrature_rule_resolution_test_t, agrees_with_recorded_samples_at_large_magnitude)
{
    EXPECT_TRUE(this->agrees_at_every_width_below(this->max_value / 4, 256));
}

// --------------------------------------------------------------------------------------------------------------------
// observed transitions
// --------------------------------------------------------------------------------------------------------------------

TYPED_TEST_P(quadrature_rule_resolution_test_t, classification_changes_once_within_binade)
{
    using scalar_t = TypeParam;
    EXPECT_EQ(this->transitions_below(scalar_t{3.5}, 256), 1);
}

// an observation for this binade, not a threshold the classification uses
TYPED_TEST_P(quadrature_rule_resolution_test_t, within_binade_transition_lies_between_117_and_118_steps)
{
    using scalar_t = TypeParam;
    auto const right = scalar_t{3.5};
    EXPECT_THAT((std::vector{this->sut.resolves(this->step(right, -117), right),
                    this->sut.resolves(this->step(right, -118), right)}),
        ElementsAre(false, true));
}

// 118 steps would resolve within one binade, but this interval straddles 2, where the spacing halves
TYPED_TEST_P(quadrature_rule_resolution_test_t, straddle_of_118_steps_ending_one_step_above_2_is_unresolved)
{
    using scalar_t = TypeParam;
    auto const right = this->step(scalar_t{2}, 1);
    auto const left = this->step(right, -118);
    EXPECT_THAT((std::vector{this->sut.resolves(left, right), this->sut.resolves(right, left)}), Each(false));
}

// Moving the upper bound further above 2 moves the transition. Both sides of each transition are checked, in both
// orientations and mirrored below zero. A typed suite cannot also be value-parameterized, so the cases are looped.
TYPED_TEST_P(quadrature_rule_resolution_test_t, asymmetric_straddles_of_2_transition_where_observed)
{
    using scalar_t = TypeParam;
    for (auto const [steps_above_two, first_resolved_width] : this->straddle_cases)
    {
        SCOPED_TRACE(testing::Message() << "steps above 2: " << steps_above_two);
        auto const right = this->step(scalar_t{2}, steps_above_two);
        auto const unresolved = this->step(right, -(first_resolved_width - 1));
        auto const resolved = this->step(right, -first_resolved_width);

        EXPECT_THAT((std::vector{this->sut.resolves(unresolved, right), this->sut.resolves(right, unresolved),
                        this->sut.resolves(-right, -unresolved), this->sut.resolves(-unresolved, -right)}),
            Each(false));
        EXPECT_THAT((std::vector{this->sut.resolves(resolved, right), this->sut.resolves(right, resolved),
                        this->sut.resolves(-right, -resolved), this->sut.resolves(-resolved, -right)}),
            Each(true));
    }
}

REGISTER_TYPED_TEST_SUITE_P(quadrature_rule_resolution_test_t, zero_width_is_unresolved, infinite_bound_is_unresolved,
    negative_infinite_bound_is_unresolved, nan_bound_is_unresolved, overflowing_width_is_unresolved,
    collapsed_half_width_is_unresolved, ordinary_interval_is_resolved, reversed_ordinary_interval_is_resolved,
    negative_interval_is_resolved, nearly_widest_interval_is_resolved, operations_sample_identical_coordinates,
    agrees_with_recorded_samples_within_binade, agrees_with_recorded_samples_across_binade,
    agrees_with_recorded_samples_below_zero, agrees_with_recorded_samples_among_subnormals,
    agrees_with_recorded_samples_across_smallest_normal, agrees_with_recorded_samples_at_large_magnitude,
    classification_changes_once_within_binade, within_binade_transition_lies_between_117_and_118_steps,
    straddle_of_118_steps_ending_one_step_above_2_is_unresolved, asymmetric_straddles_of_2_transition_where_observed);

} // namespace
} // namespace crv::quadrature::rules
