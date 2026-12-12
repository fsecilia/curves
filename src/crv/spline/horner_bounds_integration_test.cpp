// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_bounds.hpp"
#include <crv/math/shifter.hpp>
#include <crv/test/test.hpp>
#include <utility>

namespace crv::spline {
namespace {

struct horner_bounds_integration_test_t : Test
{
    using shifter_t = shifter_t<rounding_modes::shr::fast::nearest_up>;
    using propagator_t = horner_bounds_propagator_t<int8_t, shifter_t>;
    using bounds_t = propagator_t::bounds_t;
    using aligned_bounds_t = propagator_t::aligned_bounds_t;
    propagator_t propagate{.shifter = shifter_t{}};

    static_assert([] {
        auto const propagate_bounds = propagator_t{.shifter = shifter_t{}};
        auto bounds = bounds_t{3, 3};
        auto aligned = aligned_bounds_t{};
        return propagate_bounds.try_apply(bounds, -5, 0, 2) && propagate_bounds.try_apply(bounds, 2, 0, 2)
            && bounds == bounds_t{-8, 4} && propagate_bounds.try_align(bounds, 1, aligned)
            && aligned == aligned_bounds_t{-4, 2};
    }());
};

struct horner_step_case_t
{
    using bounds_t = horner_bounds_integration_test_t::bounds_t;
    bounds_t initial;
    int8_t coefficient;
    int_t shift;
    int8_t width;
    bool success;
    bounds_t expected;
};

struct horner_step_integration_test_t : horner_bounds_integration_test_t, WithParamInterface<horner_step_case_t>
{};

horner_step_case_t const step_cases[] = {
    // zero, constant and signed products
    {{0, 0}, 0, 0, max<int8_t>(), true, {0, 0}},
    {{0, 0}, 9, 0, max<int8_t>(), true, {9, 9}},
    {{3, 3}, 0, 0, 2, true, {0, 6}},
    {{-3, -3}, 0, 0, 2, true, {-6, 0}},
    {{-3, 5}, 0, 0, 2, true, {-6, 10}},
    {{-3, 5}, 7, 0, 0, true, {7, 7}},
    // opposing coefficient narrows the signed enclosure
    {{3, 3}, -5, 0, 2, true, {-5, 1}},
    {{-5, 1}, 2, 0, 2, true, {-8, 4}},
    {{-3, 5}, -2, 0, 1, true, {-5, 3}},
    // nearest-up ties and rounding carry
    {{-3, 3}, 0, 1, 1, true, {-1, 2}},
    {{-1, 1}, 0, 1, 1, true, {0, 1}},
    {{-1, 1}, 0, 2, 1, true, {0, 0}},
    {{31, 31}, 0, 2, 1, true, {0, 8}},
    // exact narrow limits and maximal shift bias
    {{min<int8_t>(), max<int8_t>()}, 0, 0, 1, true, {min<int8_t>(), max<int8_t>()}},
    {{min<int8_t>(), max<int8_t>()}, 0, 15, max<int8_t>(), true, {0, 0}},
    {{min<int8_t>(), max<int8_t>()}, 0, 7, max<int8_t>(), true, {-127, 126}},
    // product must fit before addition, even when the sum would fit
    {{64, 64}, -1, 0, 2, false, {64, 64}},
    {{-65, -65}, 2, 0, 2, false, {-65, -65}},
    // rounding itself can make a product too large
    {{85, 85}, 0, 1, 3, false, {85, 85}},
    // addition must fit separately
    {{max<int8_t>(), max<int8_t>()}, 1, 0, 1, false, {max<int8_t>(), max<int8_t>()}},
    {{min<int8_t>(), min<int8_t>()}, -1, 0, 1, false, {min<int8_t>(), min<int8_t>()}},
    // invalid inputs leave the original bounds intact
    {{0, 0}, 0, -1, 1, false, {0, 0}},
    {{0, 0}, 0, 16, 1, false, {0, 0}},
    {{0, 0}, 0, 0, -1, false, {0, 0}},
    {{1, 0}, 0, 0, 1, false, {1, 0}},
};

TEST_P(horner_step_integration_test_t, propagates_or_rejects)
{
    auto const& test_case = GetParam();
    auto bounds = test_case.initial;
    auto const success = propagate.try_apply(bounds, test_case.coefficient, test_case.shift, test_case.width);
    EXPECT_EQ(std::pair(success, bounds), std::pair(test_case.success, test_case.expected));
}

INSTANTIATE_TEST_SUITE_P(cases, horner_step_integration_test_t, ValuesIn(step_cases));

struct horner_alignment_case_t
{
    using bounds_t = horner_bounds_integration_test_t::bounds_t;
    using aligned_bounds_t = horner_bounds_integration_test_t::aligned_bounds_t;
    bounds_t initial;
    int_t shift;
    bool success;
    aligned_bounds_t expected;
};

struct horner_alignment_integration_test_t : horner_bounds_integration_test_t,
                                             WithParamInterface<horner_alignment_case_t>
{
    static constexpr aligned_bounds_t unchanged{3, 5};
};

horner_alignment_case_t const alignment_cases[] = {
    {{-3, 5}, 0, true, {-3, 5}},
    {{-3, 5}, 1, true, {-1, 3}},
    {{-3, 5}, -1, true, {-6, 10}},
    {{min<int8_t>(), max<int8_t>()}, 15, true, {0, 0}},
    {{min<int8_t>(), max<int8_t>()}, -8, true, {min<int16_t>(), 32512}},
    {{-1, -1}, -15, true, {min<int16_t>(), min<int16_t>()}},
    {{0, 0}, -15, true, {0, 0}},
    {{1, 1}, -15, false, {3, 5}},
    {{-2, -1}, -15, false, {3, 5}},
    {{0, 0}, 16, false, {3, 5}},
    {{0, 0}, -16, false, {3, 5}},
    {{0, 0}, min<int_t>(), false, {3, 5}},
    {{1, 0}, 0, false, {3, 5}},
};

TEST_P(horner_alignment_integration_test_t, aligns_or_rejects)
{
    auto const& test_case = GetParam();
    auto result = unchanged;
    auto const success = propagate.try_align(test_case.initial, test_case.shift, result);
    EXPECT_EQ(std::pair(success, result), std::pair(test_case.success, test_case.expected));
}

INSTANTIATE_TEST_SUITE_P(cases, horner_alignment_integration_test_t, ValuesIn(alignment_cases));

TEST_F(horner_bounds_integration_test_t, production_width_extreme_product_and_bias)
{
    using production_bounds_t = integer_interval_t<int64_t>;
    auto const production_propagate = horner_bounds_propagator_t<int64_t, shifter_t>{.shifter = shifter_t{}};
    auto bounds = production_bounds_t{min<int64_t>(), max<int64_t>()};
    auto const success = production_propagate.try_apply(bounds, 0, 127, max<int64_t>());
    EXPECT_EQ(std::pair(success, bounds), (std::pair{true, production_bounds_t{0, 0}}));
}

TEST_F(horner_bounds_integration_test_t, alternate_rounding_mode)
{
    using truncating_bounds_t = integer_interval_t<int8_t>;
    using truncating_shifter_t = crv::shifter_t<rounding_modes::shr::truncate>;
    auto const truncating_propagate
        = horner_bounds_propagator_t<int8_t, truncating_shifter_t>{.shifter = truncating_shifter_t{}};
    auto bounds = truncating_bounds_t{-3, 3};
    auto const success = truncating_propagate.try_apply(bounds, 0, 1, 1);
    EXPECT_EQ(std::pair(success, bounds), (std::pair{true, truncating_bounds_t{-2, 1}}));
}

} // namespace
} // namespace crv::spline
