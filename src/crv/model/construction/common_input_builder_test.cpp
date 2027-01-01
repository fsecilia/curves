// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "common_input_builder.hpp"
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::model::construction {
namespace {

struct common_input_builder_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    // squares its input, so a scale that is applied to the output instead gives a different value and slope
    struct curve_t
    {
        using scalar_t = common_input_builder_test_t::scalar_t;
        input_domain_t domain{0.0, 16.0};
        std::vector<scalar_t> points{};

        [[nodiscard]] auto operator()(scalar_t input) const noexcept -> scalar_t { return input * input; }
        [[nodiscard]] auto operator()(jet_t input) const noexcept -> jet_t { return input * input; }
        [[nodiscard]] auto input_domain() const noexcept -> input_domain_t { return domain; }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    struct log_native_curve_t : curve_t
    {
        [[nodiscard]] auto evaluate_log(scalar_t log_input) const noexcept -> scalar_t { return 2 * log_input; }
        [[nodiscard]] auto evaluate_log(jet_t log_input) const noexcept -> jet_t { return scalar_t{2} * log_input; }
    };

    using sut_t = common_input_builder_t<scalar_t>;

    // whatever composes over the result needs to know whether it can use logarithms
    static_assert(curves::is_log_native_curve<sut_t::shaped_curve_t<log_native_curve_t>, scalar_t>);
    static_assert(curves::is_curve<sut_t::shaped_curve_t<curve_t>, scalar_t>);
    static_assert(!curves::is_log_native_curve<sut_t::shaped_curve_t<curve_t>, scalar_t>);

    common_curve_config_t config;
    sut_t const sut{};

    template <typename curve_t> [[nodiscard]] auto build(curve_t curve) const { return sut(std::move(curve), config); }
    [[nodiscard]] auto build() const { return build(curve_t{}); }
};

//
// default scale
//

TEST_F(common_input_builder_test_t, default_scale_preserves_value)
{
    EXPECT_EQ(build().value()(0.1), curve_t{}(0.1));
}

TEST_F(common_input_builder_test_t, default_scale_preserves_jet)
{
    EXPECT_EQ(build().value()(jet_t{0.1, 0.3}), curve_t{}(jet_t{0.1, 0.3}));
}

TEST_F(common_input_builder_test_t, default_scale_preserves_domain)
{
    auto const domain = input_domain_t{0.1, std::numeric_limits<scalar_t>::max()};
    EXPECT_EQ(build(curve_t{.domain = domain}).value().input_domain(), domain);
}

TEST_F(common_input_builder_test_t, default_scale_preserves_critical_points)
{
    auto const points = std::vector<scalar_t>{0.1, 0.3, 7.0};
    EXPECT_EQ(build(curve_t{.points = points}).value().critical_points(), points);
}

//
// authored scale
//

struct input_scale_case_t
{
    char const* name;
    float_t scale;
    float_t value; // at 3
    float_t slope; // at 3
    float_t domain_end;
    float_t critical_point;
};

struct common_input_builder_scale_test_t : common_input_builder_test_t, WithParamInterface<input_scale_case_t>
{
    common_input_builder_scale_test_t() { config.scale.input.value(GetParam().scale); }
};

TEST_P(common_input_builder_scale_test_t, scales_input_of_scalar)
{
    EXPECT_EQ(build().value()(3.0), GetParam().value);
}

TEST_P(common_input_builder_scale_test_t, scales_slope_by_chain_rule)
{
    EXPECT_EQ(build().value()(jet_t{3.0, 1.0}), (jet_t{GetParam().value, GetParam().slope}));
}

TEST_P(common_input_builder_scale_test_t, divides_domain)
{
    EXPECT_EQ(build().value().input_domain().last(), GetParam().domain_end);
}

TEST_P(common_input_builder_scale_test_t, keeps_origin_in_domain)
{
    EXPECT_TRUE(build().value().input_domain().contains(0.0));
}

TEST_P(common_input_builder_scale_test_t, divides_critical_points)
{
    EXPECT_THAT(build(curve_t{.points = {6.0}}).value().critical_points(), ElementsAre(GetParam().critical_point));
}

TEST_P(common_input_builder_scale_test_t, shifts_logarithm_of_input)
{
    auto const expected = 2 * (std::log(GetParam().scale) + 5.0);
    EXPECT_EQ(build(log_native_curve_t{}).value().evaluate_log(5.0), expected);
}

// d(log v) does not depend on the scale
TEST_P(common_input_builder_scale_test_t, preserves_tangent_of_logarithm)
{
    EXPECT_EQ(tangent(build(log_native_curve_t{}).value().evaluate_log(jet_t{5.0, 7.0})), 14.0);
}

input_scale_case_t const input_scale_cases[] = {
    {.name = "below_one", .scale = 0.5, .value = 2.25, .slope = 1.5, .domain_end = 32.0, .critical_point = 12.0},
    {.name = "above_one", .scale = 2.0, .value = 36.0, .slope = 24.0, .domain_end = 8.0, .critical_point = 3.0},
};
INSTANTIATE_TEST_SUITE_P(scales, common_input_builder_scale_test_t, ValuesIn(input_scale_cases),
    test_name_generator_t<input_scale_case_t>{});

//
// other settings
//

TEST_F(common_input_builder_test_t, leaves_output_shaping_to_output_builder)
{
    config.scale.output.value(7.0);
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(5.0);
    EXPECT_EQ(build().value()(3.0), curve_t{}(3.0));
}

// The stage that needs the whole domain reports the missing part.
TEST_F(common_input_builder_test_t, allows_scale_that_shrinks_domain)
{
    config.scale.input.value(1000.0);
    EXPECT_FALSE(build().value().input_domain().contains(1.0));
}

// A parameter asserts that its value is finite, so only release builds can reach this check.
#if defined NDEBUG

TEST_F(common_input_builder_test_t, rejects_nonfinite_input_scale)
{
    config.scale.input.value(std::numeric_limits<float_t>::quiet_NaN());
    EXPECT_EQ(build().error(), common_input_error_t::input_scale_not_finite);
}

#endif // #if defined NDEBUG

} // namespace
} // namespace crv::model::construction
