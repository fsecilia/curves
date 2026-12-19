// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_candidate.hpp"
#include <crv/math/limits.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::spline {
namespace {

struct horner_candidate_test_t : Test
{
    using x_t = fixed_t<int8_t, 2>;
    using y_t = fixed_t<int8_t, 3>;
    using traits_t = traits_t<unpacked_field_t<int8_t>, y_t>;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using source_term_t = scaled_int_t<int16_t>;
    using source_t = horner_terms_t<source_term_t>;
    using quantized_t = std::optional<int8_t>;

    static constexpr auto layout
        = segment_layout_t<field_layout_t<uint8_t>>{.intermediate = {2, false}, .final = {3, true}};

    struct mock_coefficient_quantizer_t
    {
        virtual ~mock_coefficient_quantizer_t() = default;
        MOCK_METHOD(quantized_t, call, (source_term_t, int_t, int8_t, int8_t), (const, noexcept));
    };
    StrictMock<mock_coefficient_quantizer_t> mock_quantize;

    struct coefficient_quantizer_t
    {
        mock_coefficient_quantizer_t* mock;
        auto operator()(source_term_t source, int_t exponent, int8_t lower, int8_t upper) const noexcept -> quantized_t
        {
            return mock->call(source, exponent, lower, upper);
        }
    };

    struct mock_segment_validator_t
    {
        virtual ~mock_segment_validator_t() = default;
        MOCK_METHOD(segment_validation_t, classify, (unpacked_segment_t const&, x_t, x_t), (const, noexcept));
    };
    StrictMock<mock_segment_validator_t> mock_validate;

    struct segment_validator_t
    {
        mock_segment_validator_t* mock;
        auto classify(unpacked_segment_t const& segment, x_t width, x_t origin) const noexcept -> segment_validation_t
        {
            return mock->classify(segment, width, origin);
        }
    };

    using rejection_t = horner_candidate_rejection_t;
    static constexpr auto unencodable = std::unexpected{rejection_t::unencodable};

    using sut_t = horner_candidate_builder_t<traits_t, x_t, layout, coefficient_quantizer_t, segment_validator_t>;
    sut_t sut{.quantize = {&mock_quantize}, .validate = {&mock_validate}};
    source_t const source{{13, -8}, {-17, -9}, {19, -7}};
    horner_exponents_t const exponents{-4, -5, -5};
    x_t const width = x_t::literal(7);
    x_t const origin = x_t::literal(9);
    y_t const g0 = y_t::literal(11);

    auto expect_d(quantized_t value) -> void
    {
        EXPECT_CALL(mock_quantize, call(source.d, exponents.d, -32, 31)).WillOnce(Return(value));
    }
    auto expect_c(quantized_t value) -> void
    {
        EXPECT_CALL(mock_quantize, call(source.c, exponents.c, -32, 31)).WillOnce(Return(value));
    }
    auto expect_b(quantized_t value) -> void
    {
        EXPECT_CALL(mock_quantize, call(source.b, exponents.b, -16, 15)).WillOnce(Return(value));
    }
};

TEST_F(horner_candidate_test_t, rejects_empty_interval)
{
    EXPECT_EQ(sut(source, exponents, g0, x_t{0}, origin), unencodable);
}

TEST_F(horner_candidate_test_t, rejects_negative_width)
{
    EXPECT_EQ(sut(source, exponents, g0, x_t::literal(-1), origin), unencodable);
}

struct invalid_exponents_test_t : horner_candidate_test_t, WithParamInterface<horner_exponents_t>
{};

horner_exponents_t const invalid_exponents[] = {
    {-2, -5, -5}, // negative d shift
    {-7, -5, -5}, // oversized d shift
    {-2, -2, -5}, // negative c shift
    {-7, -7, -5}, // oversized c shift
    {2, 2, 2}, // final shift below minimum
    {-7, -7, -7}, // final shift above maximum
    {min<int_t>(), max<int_t>(), -5},
    {max<int_t>(), min<int_t>(), -5},
    {0, 0, min<int_t>()},
    {0, 0, max<int_t>()},
    {min<int_t>(), min<int_t>(), min<int_t>()},
    {max<int_t>(), max<int_t>(), max<int_t>()},
};

TEST_P(invalid_exponents_test_t, rejects_unencodable_shifts_before_quantization)
{
    EXPECT_EQ(sut(source, GetParam(), g0, width, origin), unencodable);
}

INSTANTIATE_TEST_SUITE_P(cases, invalid_exponents_test_t, ValuesIn(invalid_exponents));

TEST_F(horner_candidate_test_t, rejects_unrepresentable_d)
{
    expect_d(std::nullopt);
    EXPECT_EQ(sut(source, exponents, g0, width, origin), unencodable);
}

TEST_F(horner_candidate_test_t, rejects_unrepresentable_c)
{
    InSequence sequence;
    expect_d(7);
    expect_c(std::nullopt);
    EXPECT_EQ(sut(source, exponents, g0, width, origin), unencodable);
}

TEST_F(horner_candidate_test_t, rejects_unrepresentable_b)
{
    InSequence sequence;
    expect_d(7);
    expect_c(-3);
    expect_b(std::nullopt);
    EXPECT_EQ(sut(source, exponents, g0, width, origin), unencodable);
}

struct validation_rejection_case_t
{
    segment_validation_t validation;
    horner_candidate_rejection_t rejection;
};

struct validation_rejection_test_t : horner_candidate_test_t, WithParamInterface<validation_rejection_case_t>
{};

validation_rejection_case_t const validation_rejection_cases[] = {
    {segment_validation_t::unsafe, horner_candidate_rejection_t::unsafe},
    {segment_validation_t::range_unproved, horner_candidate_rejection_t::range_unproved},
};

TEST_P(validation_rejection_test_t, reports_why_validation_rejected_the_candidate)
{
    InSequence sequence;
    expect_d(7);
    expect_c(-3);
    expect_b(5);
    EXPECT_CALL(mock_validate, classify((unpacked_segment_t{{7, 1}, {-3, 2}, {5, 2}, g0}), width, origin))
        .WillOnce(Return(GetParam().validation));
    EXPECT_EQ(sut(source, exponents, g0, width, origin), std::unexpected{GetParam().rejection});
}

INSTANTIATE_TEST_SUITE_P(cases, validation_rejection_test_t, ValuesIn(validation_rejection_cases));

struct accepted_case_t
{
    horner_exponents_t exponents;
    horner_terms_t<int_t> shifts;
    horner_terms_t<int8_t> quantized;
};

struct accepted_candidate_test_t : horner_candidate_test_t, WithParamInterface<accepted_case_t>
{};

accepted_case_t const accepted_cases[] = {
    {{-4, -5, -5}, {1, 2, 2}, {7, -3, 5}},
    {{-1, -3, -5}, {0, 0, 2}, {0, 7, 0}},
    {{-7, -6, -5}, {3, 3, 2}, {-32, 31, -16}},
    {{1, 1, 1}, {2, 2, -4}, {0, 0, 15}},
    {{-6, -6, -6}, {2, 2, 3}, {7, 0, -1}},
    {{-4, -5, -5}, {1, 2, 2}, {0, 0, 0}},
};

TEST_P(accepted_candidate_test_t, preserves_selected_radices_and_injected_significands)
{
    auto const& test_case = GetParam();
    auto const e = test_case.exponents;
    auto const q = test_case.quantized;
    auto const s = test_case.shifts;
    auto const expected = unpacked_segment_t{{q.d, s.d}, {q.c, s.c}, {q.b, s.b}, g0};
    InSequence sequence;
    EXPECT_CALL(mock_quantize, call(source.d, e.d, -32, 31)).WillOnce(Return(q.d));
    EXPECT_CALL(mock_quantize, call(source.c, e.c, -32, 31)).WillOnce(Return(q.c));
    EXPECT_CALL(mock_quantize, call(source.b, e.b, -16, 15)).WillOnce(Return(q.b));
    EXPECT_CALL(mock_validate, classify(expected, width, origin)).WillOnce(Return(segment_validation_t::valid));
    EXPECT_EQ(sut(source, e, g0, width, origin), expected);
}

INSTANTIATE_TEST_SUITE_P(cases, accepted_candidate_test_t, ValuesIn(accepted_cases));

} // namespace
} // namespace crv::spline
