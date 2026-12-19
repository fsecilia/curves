// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_candidate.hpp"
#include <crv/math/limits.hpp>
#include <crv/math/rounding_mode.hpp>
#include <crv/math/shifter.hpp>
#include <crv/spline/construction/segment/coefficient_quantizer.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

struct horner_candidate_integration_test_t : Test
{
    static constexpr auto unencodable = std::unexpected{horner_candidate_rejection_t::unencodable};
    static constexpr auto unsafe = std::unexpected{horner_candidate_rejection_t::unsafe};
    static constexpr auto range_unproved = std::unexpected{horner_candidate_rejection_t::range_unproved};

    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using source_t = horner_terms_t<scaled_int_t<int64_t>>;
    using coefficient_shifter_t = shifter_t<rounding_modes::shr::nearest_even>;
    using coefficient_quantizer_t = coefficient_quantizer_t<policy_t::significand_t, coefficient_shifter_t>;
    using candidate_t = horner_candidate_builder_t<policy_t::traits_t, x_t, policy_t::segment_layout,
        coefficient_quantizer_t, policy_t::segment_validator_t>;

    static constexpr auto validate = policy_t::segment_validator_t{.propagate = {.shifter = {}}};
    static constexpr auto build = candidate_t{.quantize = {.shifter = {}}, .validate = validate};
    static constexpr auto pack = policy_t::segment_packer_t{.pack_field = {}};
    static constexpr auto one_quantum = x_t::literal(1);
    static constexpr auto narrow_exponents = horner_exponents_t{51, -1, -53};
    static constexpr auto ordinary_exponents = horner_exponents_t{-53, -53, -53};
    static constexpr auto ordinary_source = source_t{{3, -2}, {-1, -1}, {1, 0}};

    // A wider source significand is rounded before it is narrowed to the packed field.
    static_assert(build(horner_terms_t<scaled_int_t<int128_t>>{{int128_t{3} << 100, -102}, {0, 0}, {0, 0}},
                      ordinary_exponents, y_t{0}, x_t{1}, x_t{0})
        == policy_t::unpacked_segment_t{{int64_t{3} << 51, 52}, {0, 52}, {0, 0}, y_t{0}});
};

struct one_quantum_case_t
{
    horner_candidate_integration_test_t::source_t source;
    int64_t left;
    int64_t right;
};

struct one_quantum_test_t : horner_candidate_integration_test_t, WithParamInterface<one_quantum_case_t>
{};

one_quantum_case_t const one_quantum_cases[] = {
    {{{0, 0}, {3, 50}, {0, 0}}, 0, int64_t{3} << 51},
    {{{0, 0}, {3, 50}, {1, 0}}, int64_t{1} << 53, int64_t{7} << 51},
    {{{3, 102}, {0, 0}, {0, 0}}, 0, int64_t{3} << 51},
    {{{3, 102}, {0, 0}, {1, 0}}, int64_t{1} << 53, int64_t{7} << 51},
    {{{-3, 102}, {0, 0}, {-1, 0}}, -(int64_t{1} << 53), -(int64_t{7} << 51)},
    {{{0, 0}, {-3, 50}, {0, 0}}, 0, -(int64_t{3} << 51)},
    {{{0, 0}, {0, 0}, {0, 0}}, 0, 0},
    // The interior coefficient quantizes to zero; the leading coefficient still contributes.
    {{{3, 102}, {1, -3}, {1, 0}}, int64_t{1} << 53, int64_t{7} << 51},
};

TEST_P(one_quantum_test_t, packs_and_evaluates_both_closed_endpoints)
{
    auto const& test_case = GetParam();
    auto const result = build(test_case.source, narrow_exponents, y_t{0}, one_quantum, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    ASSERT_TRUE(validate(segment, one_quantum, x_t{0}));
    EXPECT_EQ(segment(x_t{0}, x_t{0}).value, test_case.left);
    EXPECT_EQ(segment(one_quantum, x_t{0}).value, test_case.right);
}

INSTANTIATE_TEST_SUITE_P(cases, one_quantum_test_t, ValuesIn(one_quantum_cases));

TEST_F(horner_candidate_integration_test_t, preserves_ordinary_signed_polynomial)
{
    auto const result = build(ordinary_source, ordinary_exponents, y_t{0}, x_t{1}, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{0}, x_t{0}).value, int64_t{1} << 53);
    EXPECT_EQ(segment(x_t::literal(int64_t{1} << 51), x_t{0}).value, int64_t{15} << 49);
    EXPECT_EQ(segment(x_t{1}, x_t{0}).value, int64_t{5} << 51);
}

TEST_F(horner_candidate_integration_test_t, preserves_leading_contribution_through_ordinary_interior_zero)
{
    auto const source = source_t{{3, -2}, {0, 0}, {1, 0}};
    auto const result = build(source, ordinary_exponents, y_t{0}, x_t{1}, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{1}, x_t{0}).value, int64_t{7} << 51);
}

TEST_F(horner_candidate_integration_test_t, preserves_nonzero_origin_correction)
{
    auto const result = build(ordinary_source, ordinary_exponents, y_t{2}, x_t{1}, x_t{1});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{1}, x_t{1}), y_t{2});
    EXPECT_EQ(segment(x_t{2}, x_t{1}).value, int64_t{13} << 50);
}

TEST_F(horner_candidate_integration_test_t, rejects_unrepresentable_coefficient)
{
    auto const source = source_t{{3, 102}, {0, 0}, {0, 0}};
    EXPECT_EQ(build(source, ordinary_exponents, y_t{0}, one_quantum, x_t{0}), unencodable);
}

TEST_F(horner_candidate_integration_test_t, rejects_intermediate_overflow)
{
    auto const source = source_t{{3, 102}, {0, 0}, {0, 0}};
    EXPECT_EQ(build(source, narrow_exponents, y_t{0}, x_t{1}, x_t{0}), unsafe);
}

TEST_F(horner_candidate_integration_test_t, rejects_second_intermediate_overflow)
{
    auto const source = source_t{{0, 0}, {3, 50}, {0, 0}};
    EXPECT_EQ(build(source, narrow_exponents, y_t{0}, x_t{1}, x_t{0}), unsafe);
}

TEST_F(horner_candidate_integration_test_t, rejects_origin_gain_beyond_output_instead_of_saturating)
{
    // At the origin, S = 2048 is gain itself and exceeds y_t. It was formerly admitted and saturated.
    auto const source = source_t{{0, 0}, {0, 0}, {1, 11}};
    auto const exponents = horner_exponents_t{115, 63, 11};
    EXPECT_EQ(build(source, exponents, y_t{0}, x_t{1}, x_t{0}), range_unproved);
}

TEST_F(horner_candidate_integration_test_t, rejects_anchor_without_output_headroom)
{
    // The exact anchor y_min is representable but lacks the nonzero-origin quotient proof's two units of headroom.
    auto const source = source_t{{0, 0}, {0, 0}, {1, 11}};
    auto const exponents = horner_exponents_t{115, 63, 11};
    EXPECT_EQ(build(source, exponents, y_t::literal(min<int64_t>()), x_t{1}, x_t{1}), range_unproved);
}

TEST_F(horner_candidate_integration_test_t, preserves_radix_at_final_right_shift_limit)
{
    // S(256) = 2^-56, which is one eighth of an output quantum.
    auto const source = source_t{{0, 0}, {1, -64}, {0, 0}};
    auto const exponents = horner_exponents_t{-64, -116, -116};
    auto const result = build(source, exponents, y_t{0}, x_t{256}, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{256}, x_t{0}), y_t{0});
}

TEST_F(horner_candidate_integration_test_t, rejects_out_of_range_final_radix_instead_of_clamping)
{
    auto const source = source_t{{0, 0}, {1, -64}, {0, 0}};
    auto const exponents = horner_exponents_t{-64, -116, -117};
    EXPECT_EQ(build(source, exponents, y_t{0}, x_t{256}, x_t{0}), unencodable);
}

TEST_F(horner_candidate_integration_test_t, rejects_unrepresentable_right_coordinate)
{
    EXPECT_EQ(build(ordinary_source, ordinary_exponents, y_t{0}, x_t{1}, x_t::literal(max<int64_t>())), unsafe);
}

TEST_F(horner_candidate_integration_test_t, rejects_negative_origin)
{
    EXPECT_EQ(build(ordinary_source, ordinary_exponents, y_t{0}, x_t{1}, x_t::literal(-1)), unsafe);
}

} // namespace
} // namespace crv::spline
