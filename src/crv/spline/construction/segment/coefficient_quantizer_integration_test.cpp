// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "coefficient_quantizer.hpp"
#include <crv/math/shifter.hpp>
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

struct coefficient_quantizer_integration_test_t : Test
{
    using shifter_t = shifter_t<rounding_modes::shr::nearest_even>;
    static constexpr auto quantize = coefficient_quantizer_t<int64_t, shifter_t>{.shifter = {}};
    static constexpr auto lower = -(int64_t{1} << 56);
    static constexpr auto upper = (int64_t{1} << 56) - 1;

    static_assert(quantize(scaled_int_t<int64_t>{3, 0}, -3, lower, upper) == 24);
    static_assert(quantize(scaled_int_t<int64_t>{-3, 0}, -3, lower, upper) == -24);
    static_assert(quantize(scaled_int_t<int64_t>{-1, 63}, 0, min<int64_t>(), max<int64_t>()) == min<int64_t>());
};

struct integration_case_t
{
    scaled_int_t<int64_t> source;
    int_t exponent;
    std::optional<int64_t> expected;
};

struct real_quantization_test_t : coefficient_quantizer_integration_test_t, WithParamInterface<integration_case_t>
{};

integration_case_t const integration_cases[] = {
    {{3, 0}, 1, 2},
    {{5, 0}, 1, 2},
    {{-3, 0}, 1, -2},
    {{-5, 0}, 1, -2},
    {{1, 0}, 1, 0},
    {{-1, 0}, 1, 0},
    {{(int64_t{1} << 53) - 1, -53}, -56, (int64_t{1} << 56) - 8},
    {{-((int64_t{1} << 53) - 1), -53}, -56, -(int64_t{1} << 56) + 8},
    {{int64_t{1} << 52, -52}, -56, std::nullopt},
    {{-(int64_t{1} << 52), -52}, -56, -(int64_t{1} << 56)},
    {{max<int64_t>(), 0}, 63, 1},
    {{min<int64_t>(), 0}, 63, -1},
    {{min<int64_t>(), 0}, 64, 0},
    {{max<int64_t>(), 0}, 64, 0},
    {{max<int64_t>(), 0}, 7, std::nullopt}, // rounding carry exceeds the positive field limit
    {{min<int64_t>(), 0}, 7, -(int64_t{1} << 56)},
};

TEST_P(real_quantization_test_t, quantizes_at_requested_exponent)
{
    auto const& c = GetParam();
    EXPECT_EQ(quantize(c.source, c.exponent, lower, upper), c.expected);
}

INSTANTIATE_TEST_SUITE_P(cases, real_quantization_test_t, ValuesIn(integration_cases));

TEST_F(coefficient_quantizer_integration_test_t, extends_real_extracted_significand)
{
    using scalar_t = float64_t; // binary64 representation is part of this test
    auto const extract = float_extractor_t<scalar_t>{};
    EXPECT_EQ(quantize(extract(scalar_t{0.75}), -56, lower, upper), int64_t{3} << 54);
}

TEST_F(coefficient_quantizer_integration_test_t, extends_narrower_source_into_destination)
{
    EXPECT_EQ(quantize(scaled_int_t<int16_t>{-1, 56}, 0, lower, upper), lower);
}

TEST_F(coefficient_quantizer_integration_test_t, rounds_wider_source_before_narrowing)
{
    auto const source = scaled_int_t<int128_t>{(int128_t{1} << 112) + (int128_t{1} << 59), -112};
    EXPECT_EQ(quantize(source, -53, lower, upper), (int64_t{1} << 53) + 1);
}

TEST_F(coefficient_quantizer_integration_test_t, rejects_wider_source_without_narrowing)
{
    EXPECT_EQ(quantize(scaled_int_t<int128_t>{int128_t{1} << 100, 0}, -1, lower, upper), std::nullopt);
}

TEST_F(coefficient_quantizer_integration_test_t, rounds_wider_minimum_at_full_width)
{
    EXPECT_EQ(quantize(scaled_int_t<int128_t>{min<int128_t>(), 0}, 128, lower, upper), 0);
}

} // namespace
} // namespace crv::spline
