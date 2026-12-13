// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "segment_quantizer.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <optional>

namespace crv::spline {
namespace {

struct segment_quantizer_test_t : Test
{
    using scalar_t = float_t;
    using x_t = fixed_t<int64_t, 10>;
    using y_t = fixed_t<int64_t, 20>;
    using cubic_t = cubic_t<scalar_t>;
    using scaled_int_t = scaled_int_t<int64_t>;
    using source_t = horner_terms_t<scaled_int_t>;
    using unpacked_segment_t = unpacked_segment_t<unpacked_field_t<int64_t>, y_t>;
    using result_t = std::optional<unpacked_segment_t>;

    struct mock_float_extractor_t
    {
        virtual ~mock_float_extractor_t() = default;
        MOCK_METHOD(scaled_int_t, call, (scalar_t), (const, noexcept));
    };
    StrictMock<mock_float_extractor_t> mock_extract;

    struct float_extractor_t
    {
        using scalar_t = segment_quantizer_test_t::scalar_t;
        using scaled_int_t = segment_quantizer_test_t::scaled_int_t;
        mock_float_extractor_t* mock;

        auto operator()(scalar_t value) const noexcept -> scaled_int_t { return mock->call(value); }
    };

    struct mock_exponent_search_t
    {
        virtual ~mock_exponent_search_t() = default;
        MOCK_METHOD(result_t, call, (source_t const&, y_t, x_t, x_t), (const, noexcept));
    };
    StrictMock<mock_exponent_search_t> mock_search;

    struct exponent_search_t
    {
        using result_t = segment_quantizer_test_t::result_t;
        static constexpr auto layout
            = segment_layout_t<field_layout_t<uint64_t>>{.intermediate = {7, false}, .final = {7, true}};
        mock_exponent_search_t* mock;

        auto operator()(source_t const& source, y_t g0, x_t width, x_t origin) const noexcept -> result_t
        {
            return mock->call(source, g0, width, origin);
        }
    };

    using sut_t = segment_quantizer_t<unpacked_segment_t, float_extractor_t, exponent_search_t, x_t>;
    sut_t sut{.extract_float = {&mock_extract}, .search = {&mock_search}};

    cubic_t const cubic{1.0, -2.0, 3.0, 4.0};
    scalar_t const derivative = 7.0;
    x_t const width = x_t::literal(5);
    source_t const source{{11, -3}, {-12, 4}, {13, -5}};
    unpacked_segment_t const candidate{.d = {11, 2}, .c = {-12, 3}, .b = {13, -1}, .g0 = y_t{2}};

    void expect_extraction()
    {
        EXPECT_CALL(mock_extract, call(cubic[0])).WillOnce(Return(source.d));
        EXPECT_CALL(mock_extract, call(cubic[1])).WillOnce(Return(source.c));
        EXPECT_CALL(mock_extract, call(derivative)).WillOnce(Return(source.b));
    }
};

TEST_F(segment_quantizer_test_t, searches_original_coefficients_and_authoritative_left_derivative_with_separate_anchor)
{
    InSequence sequence;
    expect_extraction();
    EXPECT_CALL(mock_search, call(source, y_t{2}, width, x_t{2})).WillOnce(Return(candidate));

    EXPECT_EQ(sut(cubic, derivative, width, x_t{2}), candidate);
}

TEST_F(segment_quantizer_test_t, uses_zero_anchor_at_global_origin)
{
    auto first = cubic;
    first[3] = 0.0;
    auto expected = candidate;
    expected.g0 = y_t{0};
    InSequence sequence;
    expect_extraction();
    EXPECT_CALL(mock_search, call(source, y_t{0}, width, x_t{0})).WillOnce(Return(expected));

    EXPECT_EQ(sut(first, derivative, width, x_t{0}), expected);
}

TEST_F(segment_quantizer_test_t, propagates_search_exhaustion)
{
    InSequence sequence;
    expect_extraction();
    EXPECT_CALL(mock_search, call(source, y_t{2}, width, x_t{2})).WillOnce(Return(std::nullopt));

    EXPECT_FALSE(sut(cubic, derivative, width, x_t{2}));
}

TEST_F(segment_quantizer_test_t, checks_anchor_after_division_by_fixed_origin)
{
    auto const limit = std::ldexp(scalar_t{1}, std::numeric_limits<y_t::value_t>::digits - y_t::frac_bits);
    auto const origin = x_t{2};
    EXPECT_FALSE(sut.is_g0_representable({0.0, 0.0, 0.0, limit * 2.0}, origin));
    EXPECT_TRUE(sut.is_g0_representable({0.0, 0.0, 0.0, std::nextafter(limit, scalar_t{0}) * 2.0}, origin));
}

TEST_F(segment_quantizer_test_t, global_origin_does_not_require_anchor_conversion)
{
    EXPECT_TRUE(sut.is_g0_representable({0.0, 0.0, 0.0, 1e300}, x_t{0}));
}

struct nonfinite_case_t
{
    segment_quantizer_test_t::cubic_t cubic;
    segment_quantizer_test_t::scalar_t derivative;
};
struct nonfinite_test_t : segment_quantizer_test_t, WithParamInterface<nonfinite_case_t>
{};

TEST_P(nonfinite_test_t, rejects_before_extracting)
{
    EXPECT_FALSE(sut(GetParam().cubic, GetParam().derivative, width, x_t{2}));
}

nonfinite_case_t const nonfinite_cases[] = {
    {{std::numeric_limits<segment_quantizer_test_t::scalar_t>::infinity(), 0.0, 0.0, 4.0}, 1.0},
    {{0.0, std::numeric_limits<segment_quantizer_test_t::scalar_t>::quiet_NaN(), 0.0, 4.0}, 1.0},
    {{0.0, 0.0, 0.0, 4.0}, -std::numeric_limits<segment_quantizer_test_t::scalar_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(cases, nonfinite_test_t, ValuesIn(nonfinite_cases));

} // namespace
} // namespace crv::spline
