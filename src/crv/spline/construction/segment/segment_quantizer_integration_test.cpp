// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <cmath>

namespace crv::spline {
namespace {

struct segment_quantizer_integration_test_t : Test
{
    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using y_t = policy_t::y_t;
    using cubic_t = policy_t::cubic_t;
    static constexpr auto factory = spline_generator_factory_t<policy_t>{}.create_segment_factory();
    static constexpr auto validate = policy_t::segment_validator_t{.propagate = {.shifter = {}}};
};

struct endpoint_case_t
{
    segment_quantizer_integration_test_t::cubic_t cubic;
    segment_quantizer_integration_test_t::scalar_t derivative;
    segment_quantizer_integration_test_t::x_t width;
    segment_quantizer_integration_test_t::scalar_t expected;
};
struct quantized_closed_endpoint_test_t : segment_quantizer_integration_test_t, WithParamInterface<endpoint_case_t>
{};

TEST_P(quantized_closed_endpoint_test_t, evaluates_both_closed_endpoints_exactly)
{
    auto const& test_case = GetParam();
    auto const origin = x_t{0};
    auto const segment = factory(test_case.cubic, test_case.derivative, test_case.width, origin);
    ASSERT_TRUE(segment);
    EXPECT_TRUE(validate(*segment, test_case.width, origin));
    EXPECT_EQ((*segment)(origin, origin), to_fixed<y_t>(test_case.derivative));
    EXPECT_EQ((*segment)(test_case.width, origin), to_fixed<y_t>(test_case.expected));
}

using x_t = segment_quantizer_integration_test_t::x_t;
using scalar_t = segment_quantizer_integration_test_t::scalar_t;
constexpr auto linear = std::ldexp(scalar_t{0.75}, x_t::frac_bits);
constexpr auto quadratic = std::ldexp(scalar_t{0.75}, 2 * x_t::frac_bits);
endpoint_case_t const endpoint_cases[] = {
    {{0.0, linear, 0.0, 0.0}, 0.0, x_t::literal(1), 0.75},
    {{0.0, linear, 1.0, 0.0}, 1.0, x_t::literal(1), 1.75},
    {{quadratic, 0.0, 0.0, 0.0}, 0.0, x_t::literal(1), 0.75},
    {{quadratic, 0.0, 1.0, 0.0}, 1.0, x_t::literal(1), 1.75},
    {{-quadratic, 0.0, -1.0, 0.0}, -1.0, x_t::literal(1), -1.75},
    {{0.0, -linear, 0.0, 0.0}, 0.0, x_t::literal(1), -0.75},
    {{0.75, 0.0, 0.0, 0.0}, 0.0, x_t{1}, 0.75},
    {{0.75, 0.0, 1.0, 0.0}, 1.0, x_t{1}, 1.75},
    {{0.75, -0.5, 1.0, 0.0}, 1.0, x_t{1}, 1.25},
    {{0.0, 0.0, 0.0, 0.0}, 0.0, x_t{1}, 0.0},
    {{0.0, std::ldexp(scalar_t{1}, -300), 0.0, 0.0}, 0.0, x_t{1}, 0.0},
};
INSTANTIATE_TEST_SUITE_P(cases, quantized_closed_endpoint_test_t, ValuesIn(endpoint_cases));

TEST_F(segment_quantizer_integration_test_t, preserves_exact_authoritative_left_derivative)
{
    constexpr auto derivative = scalar_t{0.3};
    constexpr auto width = scalar_t{3.0};
    constexpr auto normalized
        = hermite_converter_t<scalar_t>{}(jet_t<scalar_t>{0.0, derivative * width}, jet_t<scalar_t>{1.0, 0.0});
    constexpr auto local = local_coordinate_converter_t<scalar_t>{}(normalized, width);
    static_assert(local[2] != derivative);
    auto const segment = factory(local, derivative, x_t{3}, x_t{0});
    ASSERT_TRUE(segment);
    EXPECT_EQ((*segment)(x_t{0}, x_t{0}), to_fixed<y_t>(derivative));
}

TEST_F(segment_quantizer_integration_test_t, separately_quantizes_anchor_at_nonzero_origin)
{
    auto const result = factory({0.125, 0.25, 0.5, 3.0}, 0.5, x_t{1}, x_t{2});
    ASSERT_TRUE(result);
    EXPECT_EQ(result->unpacked_segment().g0, to_fixed<y_t>(1.5));
    EXPECT_EQ((*result)(x_t{2}, x_t{2}), to_fixed<y_t>(1.5));
    EXPECT_NEAR(from_fixed<scalar_t>((*result)(x_t{3}, x_t{2})), 3.875 / 3.0, 1e-14);
}

using policy_t = segment_quantizer_integration_test_t::policy_t;
constexpr auto final_layout = policy_t::segment_layout.final;
constexpr auto factory = segment_quantizer_integration_test_t::factory;
// probes the final field's geometry at a nonzero origin over one coordinate quantum
//
// There a huge secant still weights to a representable gain: 1e20*2^-52/255 is about 87. At the origin, S is gain and
// would be rejected. The nonzero-origin anchor conversion is not constexpr, so the quantizer is checked at run time and
// the packing of the expected field at compile time.
struct final_b_boundary_test_t : Test
{
    using scalar_t = policy_t::scalar_t;
    using x_t = policy_t::x_t;

    static constexpr auto boundary_origin = x_t{255};
    static constexpr auto boundary_width = x_t::literal(1);
    static constexpr auto expected_extreme_b
        = policy_t::unpacked_field_t{.significand = 48'828'125'000'000'000, .shift = -64};
    static constexpr auto packed_extreme_b = policy_t::field_packer_t{}(expected_extreme_b, final_layout);
    static_assert(packed_extreme_b == 0x56bc75e2d6310040ULL);
    static_assert(policy_t::field_unpacker_t{}(packed_extreme_b, final_layout) == expected_extreme_b);

    scalar_t const final_b_first_unencodable_source = std::ldexp(scalar_t{1}, 67);
};

TEST_F(final_b_boundary_test_t, quantizes_largest_final_shift)
{
    auto const quantized
        = factory.quantize_segment(policy_t::cubic_t{0.0, 0.0, 0.0, 0.0}, 1e20, boundary_width, boundary_origin);
    ASSERT_TRUE(quantized.has_value());
    EXPECT_EQ(quantized->b, expected_extreme_b);
}

TEST_F(final_b_boundary_test_t, final_field_boundary_matches_layout_geometry)
{
    auto const last = std::nextafter(final_b_first_unencodable_source, scalar_t{0});
    auto const result
        = factory.quantize_segment(policy_t::cubic_t{0.0, 0.0, 0.0, 0.0}, last, boundary_width, boundary_origin);
    ASSERT_TRUE(result);
    EXPECT_TRUE(final_layout.is_encodable(result->b));
}

TEST_F(final_b_boundary_test_t, segment_factory_rejects_first_unencodable_final_b)
{
    auto const result = factory(
        policy_t::cubic_t{0.0, 0.0, 0.0, 0.0}, final_b_first_unencodable_source, boundary_width, boundary_origin);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (spline_construction_error_t<policy_t::x_t>{
            .reason = spline_construction_error_reason_t::segment_not_representable,
            .left = boundary_origin,
            .right = boundary_origin + boundary_width,
        }));
}

} // namespace
} // namespace crv::spline
