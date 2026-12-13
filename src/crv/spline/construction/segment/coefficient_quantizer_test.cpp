// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "coefficient_quantizer.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::spline {
namespace {

struct coefficient_quantizer_test_t : Test
{
    using source_t = scaled_int_t<int16_t>;
    using result_t = std::optional<int8_t>;

    struct mock_shifter_t
    {
        virtual ~mock_shifter_t() = default;
        MOCK_METHOD(int16_t, shr, (int16_t, int_t), (const, noexcept));
        MOCK_METHOD(int8_t, shl, (int8_t, int_t), (const, noexcept));
    };
    StrictMock<mock_shifter_t> mock_shifter;

    struct shifter_t
    {
        mock_shifter_t* mock;
        auto shr(int16_t value, int_t shift) const noexcept -> int16_t { return mock->shr(value, shift); }
        auto shl(int8_t value, int_t shift) const noexcept -> int8_t { return mock->shl(value, shift); }
    };

    coefficient_quantizer_t<int8_t, shifter_t> sut{.shifter = {&mock_shifter}};
};

struct direct_case_t
{
    coefficient_quantizer_test_t::source_t source;
    int_t exponent;
    int8_t lower;
    int8_t upper;
    coefficient_quantizer_test_t::result_t expected;
};

struct direct_quantization_test_t : coefficient_quantizer_test_t, WithParamInterface<direct_case_t>
{};

direct_case_t const direct_cases[] = {
    {{0, min<int_t>()}, max<int_t>(), -32, 31, 0},
    {{0, max<int_t>()}, min<int_t>(), -32, 31, 0},
    {{0, 0}, 0, 1, 31, std::nullopt},
    {{0, 0}, 0, 1, -1, std::nullopt},
    {{31, 5}, 5, -32, 31, 31},
    {{-32, -5}, -5, -32, 31, -32},
    {{32, 0}, 0, -32, 31, std::nullopt},
    {{-33, 0}, 0, -32, 31, std::nullopt},
    {{256, 0}, 0, -128, 127, std::nullopt},
    {{32767, min<int_t>()}, max<int_t>(), -32, 31, 0},
    {{-32768, 0}, 16, -32, 31, 0},
    {{-32768, 0}, 17, -32, -1, std::nullopt},
    {{1, max<int_t>()}, min<int_t>(), -32, 31, std::nullopt},
    {{-1, 8}, 0, -128, 127, std::nullopt},
    {{64, 1}, 0, -128, 127, std::nullopt},
    {{-65, 1}, 0, -128, 127, std::nullopt},
};

TEST_P(direct_quantization_test_t, handles_unshifted_and_out_of_range_shifts_without_delegation)
{
    auto const& c = GetParam();
    EXPECT_EQ(sut(c.source, c.exponent, c.lower, c.upper), c.expected);
}

INSTANTIATE_TEST_SUITE_P(cases, direct_quantization_test_t, ValuesIn(direct_cases));

struct right_shift_case_t
{
    int16_t source;
    int_t shift;
    int16_t shifted;
    coefficient_quantizer_test_t::result_t expected;
};

struct right_shift_test_t : coefficient_quantizer_test_t, WithParamInterface<right_shift_case_t>
{};

right_shift_case_t const right_shift_cases[] = {
    {7, 1, 4, 4},
    {-7, 1, -4, -4},
    {1, 1, 0, 0},
    {32767, 15, 1, 1},
    {-32768, 15, -1, -1},
    {63, 1, 32, std::nullopt},
    {-65, 1, -33, std::nullopt},
    {300, 1, 150, std::nullopt},
    {17, 2, 6, 6}, // substituted result, not the real rounded value
};

TEST_P(right_shift_test_t, consumes_injected_rounding_result)
{
    auto const& c = GetParam();
    EXPECT_CALL(mock_shifter, shr(c.source, c.shift)).WillOnce(Return(c.shifted));
    EXPECT_EQ(sut(source_t{c.source, -3}, -3 + c.shift, -32, 31), c.expected);
}

INSTANTIATE_TEST_SUITE_P(cases, right_shift_test_t, ValuesIn(right_shift_cases));

struct left_shift_case_t
{
    int8_t source;
    int_t shift;
    int8_t shifted;
    coefficient_quantizer_test_t::result_t expected;
};

struct left_shift_test_t : coefficient_quantizer_test_t, WithParamInterface<left_shift_case_t>
{};

left_shift_case_t const left_shift_cases[] = {
    {3, 3, 24, 24},
    {-4, 3, -32, -32},
    {4, 3, 32, std::nullopt},
    {-5, 3, -40, std::nullopt},
    {-1, 7, -128, std::nullopt},
    {3, 2, 13, 13}, // substituted result
};

TEST_P(left_shift_test_t, consumes_injected_exact_shift_result)
{
    auto const& c = GetParam();
    EXPECT_CALL(mock_shifter, shl(c.source, c.shift)).WillOnce(Return(c.shifted));
    EXPECT_EQ(sut(source_t{c.source, 5}, 5 - c.shift, -32, 31), c.expected);
}

INSTANTIATE_TEST_SUITE_P(cases, left_shift_test_t, ValuesIn(left_shift_cases));

} // namespace
} // namespace crv::spline
