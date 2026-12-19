// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_exponent_search.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::spline {
namespace {

struct horner_exponent_search_test_t : Test
{
    using x_t = fixed_t<int8_t, 1>;
    using y_t = fixed_t<int8_t, 1>;
    using traits_t = traits_t<unpacked_field_t<int8_t>, y_t>;
    using term_t = scaled_int_t<int16_t>;
    using source_t = horner_terms_t<term_t>;
    using unpacked_segment_t = traits_t::unpacked_segment_t;
    using result_t = std::optional<unpacked_segment_t>;
    using build_result_t = std::expected<unpacked_segment_t, horner_candidate_rejection_t>;
    using quantized_t = std::optional<int8_t>;

    static constexpr auto layout
        = segment_layout_t<field_layout_t<uint8_t>>{.intermediate = {1, false}, .final = {1, true}};

    struct mock_coefficient_quantizer_t
    {
        virtual ~mock_coefficient_quantizer_t() = default;
        MOCK_METHOD(quantized_t, call, (term_t, int_t, int8_t, int8_t), (const, noexcept));
    };
    StrictMock<mock_coefficient_quantizer_t> mock_quantize;

    struct coefficient_quantizer_t
    {
        mock_coefficient_quantizer_t* mock;
        auto operator()(term_t term, int_t exponent, int8_t lower, int8_t upper) const noexcept -> quantized_t
        {
            return mock->call(term, exponent, lower, upper);
        }
    };

    struct mock_candidate_builder_t
    {
        virtual ~mock_candidate_builder_t() = default;
        MOCK_METHOD(build_result_t, call, (source_t const&, horner_exponents_t, y_t, x_t, x_t), (const, noexcept));
    };
    StrictMock<mock_candidate_builder_t> mock_build;

    struct candidate_builder_t
    {
        mock_candidate_builder_t* mock;
        auto operator()(source_t const& source, horner_exponents_t exponents, y_t g0, x_t width,
            x_t origin) const noexcept -> build_result_t
        {
            return mock->call(source, exponents, g0, width, origin);
        }
    };

    using sut_t = horner_exponent_search_t<traits_t, x_t, layout, coefficient_quantizer_t, candidate_builder_t>;
    sut_t sut{.quantize = {&mock_quantize}, .build = {&mock_build}};
    source_t const source{{3, -2}, {-5, -3}, {7, -4}};
    y_t const g0 = y_t::literal(3);
    x_t const width = x_t::literal(5);
    x_t const origin = x_t::literal(7);
    unpacked_segment_t const candidate{{3, 0}, {-5, 1}, {7, -1}, g0};
    std::unexpected<horner_candidate_rejection_t> const unencodable{horner_candidate_rejection_t::unencodable};
    std::unexpected<horner_candidate_rejection_t> const unsafe{horner_candidate_rejection_t::unsafe};
    std::unexpected<horner_candidate_rejection_t> const range_unproved{horner_candidate_rejection_t::range_unproved};

    auto expect_quantize(term_t term, int_t exponent, quantized_t result) -> void
    {
        EXPECT_CALL(mock_quantize, call(term, exponent, -64, 63)).WillOnce(Return(result));
    }

    auto expect_d_fits_all() -> void
    {
        expect_quantize(source.d, 2, 1);
        expect_quantize(source.d, 0, 1);
        expect_quantize(source.d, -1, 1);
    }

    auto expect_c_fits_all() -> void
    {
        expect_quantize(source.c, 1, -1);
        expect_quantize(source.c, 0, -1);
        expect_quantize(source.c, -1, -1);
    }

    auto expect_b_fits_all() -> void
    {
        expect_quantize(source.b, 0, 1);
        expect_quantize(source.b, -1, 1);
    }

    auto expect_candidate(horner_exponents_t exponents, build_result_t result) -> void
    {
        EXPECT_CALL(mock_build, call(source, exponents, g0, width, origin)).WillOnce(Return(result));
    }
};

struct invalid_geometry_case_t
{
    horner_exponent_search_test_t::x_t width;
    horner_exponent_search_test_t::x_t origin;
};

struct invalid_geometry_test_t : horner_exponent_search_test_t, WithParamInterface<invalid_geometry_case_t>
{};

invalid_geometry_case_t const invalid_geometry_cases[] = {
    {horner_exponent_search_test_t::x_t{0}, horner_exponent_search_test_t::x_t{0}},
    {horner_exponent_search_test_t::x_t{-1}, horner_exponent_search_test_t::x_t{0}},
    {horner_exponent_search_test_t::x_t{1}, horner_exponent_search_test_t::x_t{-1}},
    {horner_exponent_search_test_t::x_t{1}, horner_exponent_search_test_t::x_t::literal(max<int8_t>())},
};

TEST_P(invalid_geometry_test_t, rejects_before_searching)
{
    auto const& test_case = GetParam();
    EXPECT_EQ(sut(source, g0, test_case.width, test_case.origin), std::nullopt);
}

INSTANTIATE_TEST_SUITE_P(cases, invalid_geometry_test_t, ValuesIn(invalid_geometry_cases));

TEST_F(horner_exponent_search_test_t, rejects_unrepresentable_d_before_searching)
{
    expect_quantize(source.d, 2, std::nullopt);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

TEST_F(horner_exponent_search_test_t, rejects_unrepresentable_c_before_searching)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_quantize(source.c, 1, std::nullopt);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

TEST_F(horner_exponent_search_test_t, rejects_unrepresentable_b_before_searching)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_quantize(source.b, 0, std::nullopt);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

TEST_F(horner_exponent_search_test_t, accepts_finest_allocation_and_returns_injected_candidate)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, candidate);
    EXPECT_EQ(sut(source, g0, width, origin), candidate);
}

TEST_F(horner_exponent_search_test_t, propagates_leading_exponent_constraint_to_final_exponent)
{
    InSequence sequence;
    expect_quantize(source.d, 2, 1);
    expect_quantize(source.d, 0, std::nullopt);
    expect_quantize(source.d, 1, std::nullopt);
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({2, 1, 0}, candidate);
    EXPECT_EQ(sut(source, g0, width, origin), candidate);
}

TEST_F(horner_exponent_search_test_t, propagates_middle_exponent_constraint_in_both_directions)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_quantize(source.c, 1, -1);
    expect_quantize(source.c, 0, std::nullopt);
    expect_b_fits_all();
    expect_candidate({1, 1, 0}, candidate);
    EXPECT_EQ(sut(source, g0, width, origin), candidate);
}

TEST_F(horner_exponent_search_test_t, propagates_final_exponent_constraint_to_leading_exponent)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_quantize(source.b, 0, 0);
    expect_quantize(source.b, -1, std::nullopt);
    expect_candidate({0, 0, 0}, candidate);
    EXPECT_EQ(sut(source, g0, width, origin), candidate);
}

TEST_F(horner_exponent_search_test_t, revisits_earlier_allocations_and_breaks_ties_with_finer_final_exponent)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, unencodable);
    expect_candidate({0, -1, -1}, unsafe);
    expect_candidate({0, 0, -1}, unencodable);
    expect_candidate({1, 0, -1}, unsafe);
    expect_candidate({0, 0, 0}, candidate);
    EXPECT_EQ(sut(source, g0, width, origin), candidate);
}

TEST_F(horner_exponent_search_test_t, visits_every_remaining_allocation_once_before_reporting_exhaustion)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, unencodable);
    expect_candidate({0, -1, -1}, unsafe);
    expect_candidate({0, 0, -1}, unencodable);
    expect_candidate({1, 0, -1}, unsafe);
    expect_candidate({0, 0, 0}, unencodable);
    expect_candidate({1, 0, 0}, unsafe);
    expect_candidate({1, 1, 0}, unencodable);
    expect_candidate({2, 1, 0}, unsafe);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

// The search refines rather than trying later allocations once a range proof fails. StrictMock rejects any further
// builder call, so these also show that no later allocation is tried.
TEST_F(horner_exponent_search_test_t, stops_at_unproved_range_of_finest_allocation)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, range_unproved);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

TEST_F(horner_exponent_search_test_t, stops_at_unproved_range_after_unencodable_allocation)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, unencodable);
    expect_candidate({0, -1, -1}, range_unproved);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

TEST_F(horner_exponent_search_test_t, stops_at_unproved_range_after_unsafe_allocations)
{
    InSequence sequence;
    expect_d_fits_all();
    expect_c_fits_all();
    expect_b_fits_all();
    expect_candidate({-1, -1, -1}, unsafe);
    expect_candidate({0, -1, -1}, unencodable);
    expect_candidate({0, 0, -1}, unsafe);
    expect_candidate({1, 0, -1}, range_unproved);
    EXPECT_EQ(sut(source, g0, width, origin), std::nullopt);
}

} // namespace
} // namespace crv::spline
