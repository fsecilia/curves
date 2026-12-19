// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_bounds.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <utility>

namespace crv::spline {
namespace {

struct horner_bounds_test_t : Test
{
    using bounds_t = integer_interval_t<int8_t>;
    using aligned_bounds_t = integer_interval_t<int16_t>;

    struct mock_shifter_t
    {
        virtual ~mock_shifter_t() = default;
        MOCK_METHOD(int16_t, shr, (int16_t, int_t), (const, noexcept));
        MOCK_METHOD(int16_t, shl, (int16_t, int_t), (const, noexcept));
    };
    StrictMock<mock_shifter_t> mock_shifter;

    struct shifter_t
    {
        mock_shifter_t* mock;
        auto shr(int16_t value, int_t shift) const noexcept -> int16_t { return mock->shr(value, shift); }
        auto shl(int16_t value, int_t shift) const noexcept -> int16_t { return mock->shl(value, shift); }
    };

    using sut_t = horner_bounds_propagator_t<int8_t, shifter_t>;
    sut_t sut{.shifter = {&mock_shifter}};
};

struct step_case_t
{
    using bounds_t = horner_bounds_test_t::bounds_t;
    bounds_t initial;
    int8_t coefficient;
    int_t shift;
    bounds_t coordinates;
    int16_t product_lower;
    int16_t product_upper;
    int16_t shifted_lower;
    int16_t shifted_upper;
    bool success;
    bounds_t expected;
};

struct horner_step_test_t : horner_bounds_test_t, WithParamInterface<step_case_t>
{};

step_case_t const step_cases[] = {
    {{0, 0}, 3, 7, {0, 5}, 0, 0, 0, 0, true, {3, 3}},
    {{3, 5}, -2, 1, {0, 4}, 0, 20, 0, 10, true, {-2, 8}},
    {{-5, -3}, 2, 1, {0, 4}, -20, 0, -10, 0, true, {-8, 2}},
    {{-3, 5}, 7, 1, {0, 4}, -12, 20, -6, 10, true, {1, 17}},
    {{-3, 5}, 7, 1, {0, 0}, 0, 0, 0, 0, true, {7, 7}},
    // corner products for a coordinate interval away from zero
    {{3, 5}, 0, 1, {2, 4}, 6, 20, 3, 10, true, {3, 10}},
    {{-5, -3}, 0, 1, {2, 4}, -20, -6, -10, -3, true, {-10, -3}},
    {{-3, 5}, 0, 1, {2, 4}, -12, 20, -6, 10, true, {-6, 10}},
    {{-3, 5}, 0, 1, {3, 3}, -9, 15, -4, 8, true, {-4, 8}},
    // The substituted result must determine the new bounds, not a locally constructed shifter.
    {{-3, 5}, 2, 3, {0, 4}, -12, 20, -2, 3, true, {0, 5}},
    {{64, 64}, -1, 0, {0, 2}, 0, 128, 0, 128, false, {64, 64}},
    {{-65, -65}, 2, 0, {0, 2}, -130, 0, -130, 0, false, {-65, -65}},
    {{127, 127}, 1, 0, {0, 1}, 0, 127, 0, 127, false, {127, 127}},
    {{-128, -128}, -1, 0, {0, 1}, -128, 0, -128, 0, false, {-128, -128}},
};

TEST_P(horner_step_test_t, propagates_injected_shift_results)
{
    auto const& test_case = GetParam();
    InSequence sequence;
    EXPECT_CALL(mock_shifter, shr(test_case.product_lower, test_case.shift)).WillOnce(Return(test_case.shifted_lower));
    EXPECT_CALL(mock_shifter, shr(test_case.product_upper, test_case.shift)).WillOnce(Return(test_case.shifted_upper));
    auto bounds = test_case.initial;
    auto const success = sut.try_apply(bounds, test_case.coefficient, test_case.shift, test_case.coordinates);
    EXPECT_EQ(std::pair(success, bounds), std::pair(test_case.success, test_case.expected));
}

INSTANTIATE_TEST_SUITE_P(cases, horner_step_test_t, ValuesIn(step_cases));

struct invalid_step_case_t
{
    using bounds_t = horner_bounds_test_t::bounds_t;
    bounds_t initial;
    int_t shift;
    bounds_t coordinates;
};

struct invalid_horner_step_test_t : horner_bounds_test_t, WithParamInterface<invalid_step_case_t>
{};

invalid_step_case_t const invalid_step_cases[] = {
    {{0, 0}, -1, {0, 1}},
    {{0, 0}, 16, {0, 1}},
    {{0, 0}, 0, {-1, 1}},
    {{0, 0}, 0, {2, 1}},
    {{1, 0}, 0, {0, 1}},
};

TEST_P(invalid_horner_step_test_t, rejects_without_shifting)
{
    auto const& test_case = GetParam();
    auto bounds = test_case.initial;
    auto const success = sut.try_apply(bounds, 0, test_case.shift, test_case.coordinates);
    EXPECT_EQ(std::pair(success, bounds), std::pair(false, test_case.initial));
}

INSTANTIATE_TEST_SUITE_P(cases, invalid_horner_step_test_t, ValuesIn(invalid_step_cases));

TEST_F(horner_bounds_test_t, aligns_right_through_injected_shifter)
{
    InSequence sequence;
    EXPECT_CALL(mock_shifter, shr(-3, 1)).WillOnce(Return(-1));
    EXPECT_CALL(mock_shifter, shr(5, 1)).WillOnce(Return(3));
    auto result = aligned_bounds_t{};
    auto const success = sut.try_align({-3, 5}, 1, result);
    EXPECT_EQ(std::pair(success, result), (std::pair{true, aligned_bounds_t{-1, 3}}));
}

TEST_F(horner_bounds_test_t, aligns_left_through_injected_shifter)
{
    InSequence sequence;
    EXPECT_CALL(mock_shifter, shl(-3, 1)).WillOnce(Return(-6));
    EXPECT_CALL(mock_shifter, shl(5, 1)).WillOnce(Return(10));
    auto result = aligned_bounds_t{};
    auto const success = sut.try_align({-3, 5}, -1, result);
    EXPECT_EQ(std::pair(success, result), (std::pair{true, aligned_bounds_t{-6, 10}}));
}

struct invalid_alignment_case_t
{
    horner_bounds_test_t::bounds_t initial;
    int_t shift;
};

struct invalid_horner_alignment_test_t : horner_bounds_test_t, WithParamInterface<invalid_alignment_case_t>
{};

invalid_alignment_case_t const invalid_alignment_cases[] = {
    {{0, 0}, 16},
    {{0, 0}, -16},
    {{0, 0}, min<int_t>()},
    {{1, 0}, 0},
    {{1, 1}, -15},
    {{-2, -1}, -15},
};

TEST_P(invalid_horner_alignment_test_t, rejects_without_shifting)
{
    auto const& test_case = GetParam();
    auto const unchanged = aligned_bounds_t{3, 5};
    auto result = unchanged;
    auto const success = sut.try_align(test_case.initial, test_case.shift, result);
    EXPECT_EQ(std::pair(success, result), std::pair(false, unchanged));
}

INSTANTIATE_TEST_SUITE_P(cases, invalid_horner_alignment_test_t, ValuesIn(invalid_alignment_cases));

struct weight_case_t
{
    using bounds_t = horner_bounds_test_t::bounds_t;
    using aligned_bounds_t = horner_bounds_test_t::aligned_bounds_t;
    bounds_t accumulator;
    bounds_t coordinates;
    int_t shift;
    int16_t product_lower;
    int16_t product_upper;
    aligned_bounds_t shifted;
};

// right shifts, including a zero shift, round the corner products through the injected shifter
struct horner_weight_right_test_t : horner_bounds_test_t, WithParamInterface<weight_case_t>
{};

weight_case_t const weight_right_cases[] = {
    {{3, 5}, {0, 4}, 1, 0, 20, {0, 11}},
    {{3, 5}, {2, 4}, 1, 6, 20, {3, 11}},
    {{-5, -3}, {2, 4}, 1, -20, -6, {-10, -2}},
    {{-3, 5}, {2, 4}, 0, -12, 20, {-12, 20}},
    {{-3, -3}, {3, 3}, 15, -9, -9, {0, 0}},
};

TEST_P(horner_weight_right_test_t, weights_corner_products_through_injected_shifter)
{
    auto const& test_case = GetParam();
    InSequence sequence;
    EXPECT_CALL(mock_shifter, shr(test_case.product_lower, test_case.shift)).WillOnce(Return(test_case.shifted.lower));
    EXPECT_CALL(mock_shifter, shr(test_case.product_upper, test_case.shift)).WillOnce(Return(test_case.shifted.upper));
    auto result = aligned_bounds_t{};
    auto const success = sut.try_weight(test_case.accumulator, test_case.shift, test_case.coordinates, result);
    EXPECT_EQ(std::pair(success, result), std::pair(true, test_case.shifted));
}

INSTANTIATE_TEST_SUITE_P(cases, horner_weight_right_test_t, ValuesIn(weight_right_cases));

// left shifts accept corner products exactly at the wide limits and shift them through the injected shifter
struct horner_weight_left_test_t : horner_bounds_test_t, WithParamInterface<weight_case_t>
{};

weight_case_t const weight_left_cases[] = {
    {{-3, 5}, {2, 4}, -1, -12, 20, {-24, 40}},
    {{1, 1}, {0, 1}, -14, 0, 1, {0, 16384}},
    {{-2, -1}, {1, 1}, -14, -2, -1, {-32768, -16384}},
    {{-1, -1}, {1, 1}, -15, -1, -1, {-32768, -32768}},
};

TEST_P(horner_weight_left_test_t, weights_corner_products_through_injected_shifter)
{
    auto const& test_case = GetParam();
    InSequence sequence;
    EXPECT_CALL(mock_shifter, shl(test_case.product_lower, -test_case.shift)).WillOnce(Return(test_case.shifted.lower));
    EXPECT_CALL(mock_shifter, shl(test_case.product_upper, -test_case.shift)).WillOnce(Return(test_case.shifted.upper));
    auto result = aligned_bounds_t{};
    auto const success = sut.try_weight(test_case.accumulator, test_case.shift, test_case.coordinates, result);
    EXPECT_EQ(std::pair(success, result), std::pair(true, test_case.shifted));
}

INSTANTIATE_TEST_SUITE_P(cases, horner_weight_left_test_t, ValuesIn(weight_left_cases));

struct invalid_weight_case_t
{
    using bounds_t = horner_bounds_test_t::bounds_t;
    bounds_t accumulator;
    bounds_t coordinates;
    int_t shift;
};

struct invalid_horner_weight_test_t : horner_bounds_test_t, WithParamInterface<invalid_weight_case_t>
{};

invalid_weight_case_t const invalid_weight_cases[] = {
    // shifts outside the wide type
    {{0, 0}, {0, 1}, 16},
    {{0, 0}, {0, 1}, -16},
    {{0, 0}, {0, 1}, min<int_t>()},
    // empty or negative intervals
    {{1, 0}, {0, 1}, 0},
    {{0, 0}, {-1, 1}, 0},
    {{0, 0}, {2, 1}, 0},
    // left-shifted corner products one past the wide limits
    {{1, 1}, {0, 2}, -14},
    {{-3, -3}, {1, 1}, -14},
    {{1, 1}, {1, 1}, -15},
};

TEST_P(invalid_horner_weight_test_t, rejects_without_shifting)
{
    auto const& test_case = GetParam();
    auto const unchanged = aligned_bounds_t{3, 5};
    auto result = unchanged;
    auto const success = sut.try_weight(test_case.accumulator, test_case.shift, test_case.coordinates, result);
    EXPECT_EQ(std::pair(success, result), std::pair(false, unchanged));
}

INSTANTIATE_TEST_SUITE_P(cases, invalid_horner_weight_test_t, ValuesIn(invalid_weight_cases));

} // namespace
} // namespace crv::spline
