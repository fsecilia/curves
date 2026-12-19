// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "horner_exponent_search.hpp"
#include <crv/math/rounding_mode.hpp>
#include <crv/math/shifter.hpp>
#include <crv/spline/construction/segment/coefficient_quantizer.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <tuple>

namespace crv::spline {
namespace {

struct reduced_exponent_search_test_t : Test
{
    using x_t = fixed_t<int8_t, 2>;
    using y_t = fixed_t<int8_t, 3>;
    using traits_t = traits_t<unpacked_field_t<int8_t>, y_t>;
    using term_t = scaled_int_t<int16_t>;
    using source_t = horner_terms_t<term_t>;
    using result_t = std::optional<traits_t::unpacked_segment_t>;
    using coefficient_shifter_t = shifter_t<rounding_modes::shr::nearest_even>;
    using coefficient_quantizer_t = coefficient_quantizer_t<int8_t, coefficient_shifter_t>;
    using bounds_shifter_t = shifter_t<rounding_modes::shr::fast::nearest_up>;
    using bounds_propagator_t = horner_bounds_propagator_t<int8_t, bounds_shifter_t>;
    using validator_t = segment_validator_t<traits_t, x_t, y_t, bounds_propagator_t>;
    static constexpr auto layout
        = segment_layout_t<field_layout_t<uint8_t>>{.intermediate = {2, false}, .final = {3, true}};
    using builder_t = horner_candidate_builder_t<traits_t, x_t, layout, coefficient_quantizer_t, validator_t>;
    using search_t = horner_exponent_search_t<traits_t, x_t, layout, coefficient_quantizer_t, builder_t>;

    static constexpr auto quantize = coefficient_quantizer_t{.shifter = {}};
    static constexpr auto build = builder_t{.quantize = quantize, .validate = {.propagate = {.shifter = {}}}};
    static constexpr auto search = search_t{.quantize = quantize, .build = build};

    /// result of the ordered policy reference
    struct reference_result_t
    {
        result_t candidate;
        bool stopped_at_unproved_range;
    };

    /// models the search policy by enumerating every packed shift tuple without exponent propagation or pruning
    ///
    /// The result comes from the first allocation in precision order that the builder either accepts or reports with
    /// an unproved range; the latter means no result, as the search's refinement-first policy requires. This is an
    /// ordered reference for the policy, not a proof that no later allocation is admissible.
    auto ordered_reference(source_t const& source, y_t g0, x_t width, x_t origin) const noexcept -> reference_result_t
    {
        using order_t = std::tuple<int_t, int_t, int_t>;
        auto best = reference_result_t{.candidate = result_t{}, .stopped_at_unproved_range = false};
        auto best_order = order_t{};
        auto found = false;
        for (int_t sd = 0; sd <= 3; ++sd)
        {
            for (int_t sc = 0; sc <= 3; ++sc)
            {
                for (int_t sb = -4; sb <= 3; ++sb)
                {
                    auto const eb = -3 - sb;
                    auto const ec = eb + 2 - sc;
                    auto const ed = ec + 2 - sd;
                    auto const order = order_t{ed + ec + eb, eb, ec};
                    auto const candidate = build(source, {ed, ec, eb}, g0, width, origin);
                    auto const decisive
                        = candidate || candidate.error() == horner_candidate_rejection_t::range_unproved;
                    if (decisive && (!found || order < best_order))
                    {
                        found = true;
                        best = candidate
                            ? reference_result_t{.candidate = *candidate, .stopped_at_unproved_range = false}
                            : reference_result_t{.candidate = result_t{}, .stopped_at_unproved_range = true};
                        best_order = order;
                    }
                }
            }
        }
        return best;
    }
};

TEST_F(reduced_exponent_search_test_t, matches_ordered_reference_for_signed_zero_and_unrepresentable_terms)
{
    term_t const terms[] = {{0, 0}, {3, -8}, {-3, -8}, {13, -4}, {-17, -4}, {31, 1}, {-32, 1}, {127, 8}};
    x_t const widths[] = {x_t::literal(1), x_t::literal(7), x_t::literal(31)};
    auto accepted = int_t{0};
    auto rejected = int_t{0};
    auto stopped = int_t{0};
    for (auto const d : terms)
    {
        for (auto const c : terms)
        {
            for (auto const b : terms)
            {
                auto const source = source_t{d, c, b};
                for (auto const width : widths)
                {
                    for (auto const origin : {x_t{0}, x_t::literal(5)})
                    {
                        auto const g0 = origin == x_t{0} ? y_t{0} : y_t::literal(-113);
                        auto const expected = ordered_reference(source, g0, width, origin);
                        auto const actual = search(source, g0, width, origin);
                        ASSERT_EQ(actual, expected.candidate);
                        if (actual) ++accepted;
                        else ++rejected;
                        if (expected.stopped_at_unproved_range) ++stopped;
                    }
                }
            }
        }
    }
    EXPECT_GT(accepted, 0);
    EXPECT_GT(rejected, 0);
    EXPECT_GT(stopped, 0);
}

struct production_exponent_search_test_t : Test
{
    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using source_t = horner_terms_t<scaled_int_t<int64_t>>;
    using coefficient_shifter_t = shifter_t<rounding_modes::shr::nearest_even>;
    using coefficient_quantizer_t = coefficient_quantizer_t<policy_t::significand_t, coefficient_shifter_t>;
    using builder_t = horner_candidate_builder_t<policy_t::traits_t, x_t, policy_t::segment_layout,
        coefficient_quantizer_t, policy_t::segment_validator_t>;
    using search_t = horner_exponent_search_t<policy_t::traits_t, x_t, policy_t::segment_layout,
        coefficient_quantizer_t, builder_t>;

    static constexpr auto quantize = coefficient_quantizer_t{.shifter = {}};
    static constexpr auto validate = policy_t::segment_validator_t{.propagate = {.shifter = {}}};
    static constexpr auto build = builder_t{.quantize = quantize, .validate = validate};
    static constexpr auto search = search_t{.quantize = quantize, .build = build};
    static constexpr auto pack = policy_t::segment_packer_t{.pack_field = {}};
};

struct endpoint_case_t
{
    production_exponent_search_test_t::source_t source;
    production_exponent_search_test_t::x_t width;
    int64_t left;
    int64_t right;
};

struct endpoint_test_t : production_exponent_search_test_t, WithParamInterface<endpoint_case_t>
{};

using production_x_t = production_exponent_search_test_t::x_t;
endpoint_case_t const endpoint_cases[] = {
    {{{0, 0}, {3, 50}, {0, 0}}, production_x_t::literal(1), 0, int64_t{3} << 51},
    {{{0, 0}, {3, 50}, {1, 0}}, production_x_t::literal(1), int64_t{1} << 53, int64_t{7} << 51},
    {{{3, 102}, {0, 0}, {0, 0}}, production_x_t::literal(1), 0, int64_t{3} << 51},
    {{{3, 102}, {0, 0}, {1, 0}}, production_x_t::literal(1), int64_t{1} << 53, int64_t{7} << 51},
    {{{-3, 102}, {0, 0}, {-1, 0}}, production_x_t::literal(1), -(int64_t{1} << 53), -(int64_t{7} << 51)},
    {{{0, 0}, {-3, 50}, {0, 0}}, production_x_t::literal(1), 0, -(int64_t{3} << 51)},
    {{{0, 0}, {0, 0}, {0, 0}}, production_x_t{1}, 0, 0},
    {{{3, 102}, {1, -3}, {1, 0}}, production_x_t::literal(1), int64_t{1} << 53, int64_t{7} << 51},
    {{{3, -2}, {0, 0}, {1, 0}}, production_x_t{1}, int64_t{1} << 53, int64_t{7} << 51},
    {{{3, -2}, {-1, -1}, {1, 0}}, production_x_t{1}, int64_t{1} << 53, int64_t{5} << 51},
    {{{0, 0}, {1, -64}, {0, 0}}, production_x_t{256}, 0, 0},
};

TEST_P(endpoint_test_t, finds_safe_encodings_preserving_both_closed_endpoints)
{
    auto const& test_case = GetParam();
    auto const result = search(test_case.source, y_t{0}, test_case.width, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    ASSERT_TRUE(validate(segment, test_case.width, x_t{0}));
    EXPECT_EQ(segment(x_t{0}, x_t{0}).value, test_case.left);
    EXPECT_EQ(segment(test_case.width, x_t{0}).value, test_case.right);
}

INSTANTIATE_TEST_SUITE_P(cases, endpoint_test_t, ValuesIn(endpoint_cases));

TEST_F(production_exponent_search_test_t, finds_safe_nonzero_origin_encoding)
{
    auto const source = source_t{{3, -2}, {-1, -1}, {1, 0}};
    auto const result = search(source, y_t{2}, x_t{1}, x_t{1});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    ASSERT_TRUE(validate(segment, x_t{1}, x_t{1}));
    EXPECT_EQ(segment(x_t{1}, x_t{1}), y_t{2});
    EXPECT_EQ(segment(x_t{2}, x_t{1}).value, int64_t{13} << 50);
}

TEST_F(production_exponent_search_test_t, extends_normalized_significand_to_use_available_field_precision)
{
    auto const source = source_t{{0, 0}, {0, 0}, {int64_t{1} << 52, -52}};
    auto const result = search(source, y_t{0}, x_t{1}, x_t{0});
    ASSERT_TRUE(result);
    EXPECT_EQ(result->b.significand, int64_t{1} << 55);
}

TEST_F(production_exponent_search_test_t, preserves_wider_source_significands)
{
    auto const source = horner_terms_t<scaled_int_t<int128_t>>{{int128_t{3} << 100, -102}, {0, 0}, {1, 0}};
    auto const result = search(source, y_t{0}, x_t{1}, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{1}, x_t{0}).value, int64_t{7} << 51);
}

TEST_F(production_exponent_search_test_t, handles_zero_and_rounded_zero_at_extreme_source_exponents)
{
    auto const source = source_t{{0, max<int_t>()}, {1, min<int_t>()}, {0, min<int_t>()}};
    auto const result = search(source, y_t{0}, x_t{1}, x_t{0});
    ASSERT_TRUE(result);
    auto const segment = policy_t::segment_t{pack(*result)};
    EXPECT_EQ(segment(x_t{1}, x_t{0}), y_t{0});
}

TEST_F(production_exponent_search_test_t, rejects_coefficient_outside_all_representable_exponents)
{
    auto const source = source_t{{1, max<int_t>()}, {0, 0}, {0, 0}};
    EXPECT_EQ(search(source, y_t{0}, x_t{1}, x_t{0}), std::nullopt);
}

} // namespace
} // namespace crv::spline
