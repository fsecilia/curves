// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "barycentric_interpolant.hpp"
#include <crv/test/test.hpp>
#include <array>
#include <limits>

namespace crv::quadrature::construction {
namespace {

struct barycentric_interpolant_test_t : Test
{
    using scalar_t = float_t;
    using interpolant_t = barycentric_interpolant_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    // y = x^2 + 1, with equal node spacing and values scaled by 1/16.
    interpolant_t const quadratic{
        {{{1.0, 2.0}, 0.0, 0.5}, {{2.0, 5.0}, 3.0 / 16.0, -1.0}, {{3.0, 10.0}, 8.0 / 16.0, 0.5}}, 2.0 / 16.0, 4};
};

TEST_F(barycentric_interpolant_test_t, preserves_sample_values)
{
    EXPECT_EQ(quadratic(2.0), 5.0);
}

TEST_F(barycentric_interpolant_test_t, interpolates_quadratic_at_independent_coordinate)
{
    auto const value = quadratic(2.5);
    ASSERT_TRUE(value.has_value());
    EXPECT_NEAR(*value, 7.25, limits_t::epsilon() * 8);
}

TEST_F(barycentric_interpolant_test_t, interpolates_descending_linear_function)
{
    auto const model = interpolant_t{{{{1.0, 5.0}, 0.0, -1.0}, {{2.0, 3.0}, -2.0 / 8.0, 1.0}}, 5.0 / 8.0, 3};
    EXPECT_EQ(model(1.5), 4.0);
}

TEST_F(barycentric_interpolant_test_t, constant_data_remains_constant)
{
    auto const model
        = interpolant_t{{{{1.0, 7.0}, 0.0, 0.5}, {{2.0, 7.0}, 0.0, -1.0}, {{3.0, 7.0}, 0.0, 0.5}}, 7.0 / 8.0, 3};
    EXPECT_EQ(model(1.25), 7.0);
}

TEST_F(barycentric_interpolant_test_t, preserves_small_variations_on_a_constant_background)
{
    auto const epsilon = limits_t::epsilon();
    auto const model = interpolant_t{{{{1.0, 1.0}, 0.0, 0.5}, {{2.0, 1.0 + 8 * epsilon}, 4 * epsilon, -1.0},
                                         {{3.0, 1.0 + 16 * epsilon}, 8 * epsilon, 0.5}},
        0.5, 1};
    EXPECT_EQ(model(1.5), 1.0 + 4 * epsilon);
}

TEST_F(barycentric_interpolant_test_t, evaluates_one_representable_step_from_origin)
{
    auto const model = interpolant_t{{{{0.0, 1.0}, 0.0, -1.0}, {{1.0, 2.0}, 0.25, 1.0}}, 0.25, 2};
    EXPECT_EQ(model(limits_t::denorm_min()), 1.0);
}

using limits_t = std::numeric_limits<float_t>;
using enum interpolant_error_t;

struct invalid_coordinate_case_t
{
    char const* name;
    float_t coordinate;
    interpolant_error_t reason;
};

struct barycentric_interpolant_invalid_coordinate_test_t : barycentric_interpolant_test_t,
                                                           WithParamInterface<invalid_coordinate_case_t>
{};

TEST_P(barycentric_interpolant_invalid_coordinate_test_t, rejects_coordinate)
{
    EXPECT_EQ(quadratic(GetParam().coordinate), std::unexpected{GetParam().reason});
}

invalid_coordinate_case_t const invalid_coordinate_cases[] = {
    {"nan", limits_t::quiet_NaN(), coordinate_not_finite},
    {"infinite", limits_t::infinity(), coordinate_not_finite},
    {"before_domain", 0.0, coordinate_outside_domain},
    {"after_domain", 4.0, coordinate_outside_domain},
};

INSTANTIATE_TEST_SUITE_P(coordinates, barycentric_interpolant_invalid_coordinate_test_t,
    ValuesIn(invalid_coordinate_cases), test_name_generator_t<invalid_coordinate_case_t>{});

TEST_F(barycentric_interpolant_test_t, rejects_unrepresentable_polynomial_overshoot)
{
    auto const exponent = limits_t::max_exponent;
    auto const reference = std::ldexp(limits_t::max(), -exponent);
    auto const model = interpolant_t{{{{0.0, limits_t::max()}, 0.0, 0.5}, {{1.0, limits_t::max()}, 0.0, -1.0},
                                         {{2.0, -limits_t::max()}, -2 * reference, 0.5}},
        reference, exponent};
    EXPECT_EQ(model(0.5), std::unexpected{evaluation_not_representable});
}

struct barycentric_interpolant_factory_test_t : Test
{
    using scalar_t = float_t;
    using sample_t = construction::sample_t<scalar_t>;
    using factory_t = barycentric_interpolant_factory_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    factory_t create_model;
};

TEST_F(barycentric_interpolant_factory_test_t, constructs_quadratic)
{
    auto const samples = std::array{sample_t{1.0, 2.0}, sample_t{2.0, 5.0}, sample_t{4.0, 17.0}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    auto const value = (*model)(2.5);
    ASSERT_TRUE(value.has_value());
    EXPECT_NEAR(*value, 7.25, limits_t::epsilon() * 8);
}

TEST_F(barycentric_interpolant_factory_test_t, retains_original_sample_values)
{
    auto const samples = std::array{sample_t{1.0, 2.0}, sample_t{2.0, 5.0}, sample_t{4.0, 17.0}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ((*model)(2.0), 5.0);
}

TEST_F(barycentric_interpolant_factory_test_t, constructs_all_zero_model)
{
    auto const samples = std::array{sample_t{1.0, 0.0}, sample_t{2.0, 0.0}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ((*model)(1.5), 0.0);
}

TEST_F(barycentric_interpolant_factory_test_t, preserves_small_variations_on_a_constant_background)
{
    auto const epsilon = limits_t::epsilon();
    auto const samples
        = std::array{sample_t{1.0, 1.0}, sample_t{2.0, 1.0 + 8 * epsilon}, sample_t{3.0, 1.0 + 16 * epsilon}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ((*model)(1.5), 1.0 + 4 * epsilon);
}

TEST_F(barycentric_interpolant_factory_test_t, centers_values_that_would_overflow_if_subtracted_directly)
{
    auto const samples = std::array{sample_t{0.0, -limits_t::max()}, sample_t{2.0, limits_t::max()}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ((*model)(1.0), 0.0);
}

TEST_F(barycentric_interpolant_factory_test_t, supports_subnormal_values)
{
    auto const v = limits_t::denorm_min();
    auto const samples = std::array{sample_t{0.0, v}, sample_t{2.0, 3 * v}};
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ((*model)(1.0), 2 * v);
}

struct invalid_samples_case_t
{
    char const* name;
    std::vector<sample_t<float_t>> samples;
    interpolant_error_t reason;
};

struct barycentric_interpolant_invalid_samples_test_t : barycentric_interpolant_factory_test_t,
                                                        WithParamInterface<invalid_samples_case_t>
{};

TEST_P(barycentric_interpolant_invalid_samples_test_t, rejects_invalid_or_unrepresentable_models)
{
    auto const& param = GetParam();
    EXPECT_EQ(create_model(param.samples), std::unexpected{param.reason});
}

invalid_samples_case_t const invalid_samples_cases[] = {
    {"no_samples", {}, insufficient_samples},
    {"one_sample", {{0.0, 1.0}}, insufficient_samples},
    {"nan_coordinate", {{limits_t::quiet_NaN(), 1.0}, {1.0, 2.0}}, sample_not_finite},
    {"infinite_value", {{0.0, 1.0}, {1.0, limits_t::infinity()}}, sample_not_finite},
    {"duplicate_coordinate", {{1.0, 1.0}, {1.0, 2.0}}, positions_not_increasing},
    {"reversed_coordinates", {{2.0, 1.0}, {1.0, 2.0}}, positions_not_increasing},
    {"overflowing_width", {{-limits_t::max(), 1.0}, {limits_t::max(), 2.0}}, width_not_finite},
    {"unrepresentable_weight", {{0.0, 1.0}, {limits_t::denorm_min(), 1.0}, {1.0, 1.0}}, weight_not_representable},
    {"underflowing_weight_product",
        {{0.0, 1.0}, {limits_t::denorm_min(), 1.0}, {2 * limits_t::denorm_min(), 1.0}, {1.0, 1.0}},
        weight_not_representable},
    {"unrepresentable_value_scale", {{0.0, limits_t::denorm_min()}, {1.0, limits_t::max()}},
        value_scale_not_representable},
};

INSTANTIATE_TEST_SUITE_P(samples, barycentric_interpolant_invalid_samples_test_t, ValuesIn(invalid_samples_cases),
    test_name_generator_t<invalid_samples_case_t>{});

} // namespace
} // namespace crv::quadrature::construction
