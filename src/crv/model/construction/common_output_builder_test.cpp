// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "common_output_builder.hpp"
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::model::construction {
namespace {

struct common_output_builder_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    struct curve_t
    {
        using scalar_t = common_output_builder_test_t::scalar_t;
        scalar_t intercept{2};
        scalar_t slope{3};
        curves::input_domain_t<scalar_t> domain{0.0, 10.0};
        std::vector<scalar_t> points{4};

        [[nodiscard]] auto operator()(scalar_t input) const noexcept -> scalar_t { return intercept + slope * input; }
        [[nodiscard]] auto operator()(jet_t input) const noexcept -> jet_t { return intercept + slope * input; }
        [[nodiscard]] auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return domain; }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    common_curve_config_t config;
    static constexpr auto negative_output_tolerance = scalar_t{0.25};
    common_output_builder_t<scalar_t> sut{.negative_output_tolerance = negative_output_tolerance};

    [[nodiscard]] auto build() { return sut(curve_t{}, config, scalar_t{10}); }

    [[nodiscard]] auto build(curve_t curve, scalar_t domain_end = 10)
    {
        return sut(std::move(curve), config, domain_end);
    }
};

TEST_F(common_output_builder_test_t, applies_output_scale_before_relative_offset)
{
    config.scale.output.value(2.0);
    config.anchor.height.value(5.0);

    auto const curve = build().value();

    EXPECT_EQ(curve(4.0), 33.0);
}

TEST_F(common_output_builder_test_t, output_scale_does_not_scale_relative_offset)
{
    config.scale.output.value(3.0);
    config.anchor.height.value(5.0);

    auto const curve = build().value();

    EXPECT_EQ(curve(0.0), 11.0);
}

TEST_F(common_output_builder_test_t, fixed_anchor_maps_origin_exactly_to_requested_height)
{
    config.scale.output.value(3.0);
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(5.0);

    auto const curve = build().value();

    EXPECT_EQ(curve(0.0), 5.0);
}

TEST_F(common_output_builder_test_t, changing_scale_does_not_move_fixed_anchor)
{
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(5.0);

    config.scale.output.value(2.0);
    auto const scale_two = build().value();

    config.scale.output.value(4.0);
    auto const scale_four = build().value();

    EXPECT_EQ(scale_two(0.0), scale_four(0.0));
}

TEST_F(common_output_builder_test_t, changing_scale_changes_curve_away_from_fixed_anchor)
{
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(5.0);

    config.scale.output.value(2.0);
    auto const scale_two = build().value();

    config.scale.output.value(4.0);
    auto const scale_four = build().value();

    EXPECT_NE(scale_two(1.0), scale_four(1.0));
}

TEST_F(common_output_builder_test_t, fixed_anchor_preserves_small_height_against_large_scaled_origin)
{
    config.scale.output.value(999.0);
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(1e-12);

    auto const curve = build(curve_t{.intercept = 1000.0, .slope = 0.0}).value();

    EXPECT_EQ(curve(0.0), config.anchor.height.value());
}

TEST_F(common_output_builder_test_t, positioning_leaves_jet_tangent_after_scale_unchanged)
{
    config.scale.output.value(2.0);
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(7.0);

    auto const curve = build().value();

    EXPECT_EQ(curve(jet_t{4.0, 5.0}).df, 30.0);
}

TEST_F(common_output_builder_test_t, forwards_critical_points)
{
    auto const points = std::vector<scalar_t>{4.0, 2.0, 4.0, 7.0};
    auto const curve = build(curve_t{.points = points}).value();
    EXPECT_EQ(curve.critical_points(), points);
}

TEST_F(common_output_builder_test_t, forwards_nested_domain)
{
    auto const curve = build().value();
    EXPECT_TRUE(curve.input_domain().contains(10.0));
}

// A parameter asserts that its value is finite, so only release builds can reach these checks.
#if defined NDEBUG

TEST_F(common_output_builder_test_t, rejects_nonfinite_output_scale)
{
    config.scale.output.value(std::numeric_limits<float_t>::quiet_NaN());
    EXPECT_EQ(build().error(), common_output_error_t::output_scale_not_finite);
}

TEST_F(common_output_builder_test_t, rejects_nonfinite_positioning_height)
{
    config.anchor.height.value(std::numeric_limits<float_t>::quiet_NaN());
    EXPECT_EQ(build().error(), common_output_error_t::positioning_height_not_finite);
}

#endif // #if defined NDEBUG

TEST_F(common_output_builder_test_t, rejects_negative_fixed_anchor)
{
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(-1.0);
    EXPECT_EQ(build().error(), common_output_error_t::fixed_anchor_negative);
}

TEST_F(common_output_builder_test_t, rejects_relative_offset_that_makes_origin_negative)
{
    config.anchor.height.value(-3.0);
    EXPECT_EQ(build().error(), common_output_error_t::positioned_origin_negative);
}

TEST_F(common_output_builder_test_t, accepts_negative_relative_offset_when_origin_remains_nonnegative)
{
    config.anchor.height.value(-1.0);
    EXPECT_TRUE(build());
}

TEST_F(common_output_builder_test_t, accepts_shaped_output_down_to_negative_tolerance)
{
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(0.0);

    auto const curve = build(curve_t{.slope = -0.125}).value();

    EXPECT_EQ(curve(2.0), -negative_output_tolerance);
}

TEST_F(common_output_builder_test_t, shaped_output_below_negative_tolerance_throws)
{
    using diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(0.0);

    auto const curve = build(curve_t{.slope = -0.125}).value();

    EXPECT_THAT([&] { static_cast<void>(curve(4.0)); },
        throws_diagnostic<diagnostic_t>(diagnostic_t{
            .reason = shaping::curve_evaluation_error_t::negative_finite_result,
            .operation = shaping::curve_evaluation_operation_t::output_validation,
            .coordinate = 4.0,
        }));
}

TEST_F(common_output_builder_test_t, rejects_origin_outside_nested_domain)
{
    auto const curve = curve_t{.domain = {1.0, 10.0}};
    EXPECT_EQ(build(curve).error(), common_output_error_t::origin_outside_domain);
}

TEST_F(common_output_builder_test_t, rejects_domain_end_outside_nested_domain)
{
    auto const curve = curve_t{.domain = {0.0, 9.0}};
    EXPECT_EQ(build(curve).error(), common_output_error_t::domain_end_outside_domain);
}

TEST_F(common_output_builder_test_t, rejects_scale_overflow_at_origin)
{
    config.scale.output.value(2.0);
    auto const max = std::numeric_limits<scalar_t>::max();
    auto const curve = curve_t{.intercept = max, .slope = 0.0};

    EXPECT_EQ(build(curve).error(), common_output_error_t::scaled_origin_not_representable);
}

TEST_F(common_output_builder_test_t, rejects_scale_overflow_at_domain_end)
{
    config.scale.output.value(2.0);
    auto const max = std::numeric_limits<scalar_t>::max();
    auto const curve = curve_t{.intercept = max / 2.0, .slope = max / 20.0};

    EXPECT_EQ(build(curve).error(), common_output_error_t::scaled_domain_end_not_representable);
}

// controls nested results that a well-behaved curve cannot produce
struct common_output_builder_failure_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using input_domain_t = curves::input_domain_t<scalar_t>;
    using diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        using scalar_t = common_output_builder_failure_test_t::scalar_t;
        mock_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> input_domain_t { return input_domain_t::full(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };

    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto domain_end = scalar_t{10};
    static constexpr auto midpoint = scalar_t{5};
    static constexpr auto nested_failure = diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = domain_end,
    };

    static auto validation_failure(shaping::curve_evaluation_error_t reason) -> diagnostic_t
    {
        return {.reason = reason,
            .operation = shaping::curve_evaluation_operation_t::output_validation,
            .coordinate = midpoint};
    }

    common_curve_config_t config;
    common_output_builder_t<scalar_t> sut{.negative_output_tolerance = 0.25};

    auto build() { return sut(curve_t{&mock_curve}, config, domain_end); }

    auto build_with_valid_endpoints()
    {
        EXPECT_CALL(mock_curve, scalar(scalar_t{0})).WillOnce(Return(1.0));
        EXPECT_CALL(mock_curve, scalar(domain_end)).WillOnce(Return(2.0));
        return build().value();
    }
};

struct nonfinite_endpoint_test_t : common_output_builder_failure_test_t,
                                   WithParamInterface<common_output_builder_failure_test_t::scalar_t>
{};

TEST_P(nonfinite_endpoint_test_t, origin_is_rejected_before_domain_end_is_evaluated)
{
    config.scale.output.value(0.5);
    EXPECT_CALL(mock_curve, scalar(scalar_t{0})).WillOnce(Return(GetParam()));
    EXPECT_EQ(build().error(), common_output_error_t::scaled_origin_not_representable);
}

TEST_P(nonfinite_endpoint_test_t, domain_end_is_rejected)
{
    config.scale.output.value(0.5);
    EXPECT_CALL(mock_curve, scalar(scalar_t{0})).WillOnce(Return(1.0));
    EXPECT_CALL(mock_curve, scalar(domain_end)).WillOnce(Return(GetParam()));
    EXPECT_EQ(build().error(), common_output_error_t::scaled_domain_end_not_representable);
}

INSTANTIATE_TEST_SUITE_P(outputs, nonfinite_endpoint_test_t,
    Values(common_output_builder_failure_test_t::inf_value, -common_output_builder_failure_test_t::inf_value,
        common_output_builder_failure_test_t::nan_value));

TEST_F(common_output_builder_failure_test_t, origin_evaluation_failure_propagates_unchanged)
{
    EXPECT_CALL(mock_curve, scalar(scalar_t{0})).WillOnce(throw_diagnostic_t{nested_failure});
    EXPECT_THAT([&] { static_cast<void>(build()); }, throws_diagnostic<diagnostic_t>(nested_failure));
}

TEST_F(common_output_builder_failure_test_t, domain_end_evaluation_failure_propagates_unchanged)
{
    EXPECT_CALL(mock_curve, scalar(scalar_t{0})).WillOnce(Return(1.0));
    EXPECT_CALL(mock_curve, scalar(domain_end)).WillOnce(throw_diagnostic_t{nested_failure});
    EXPECT_THAT([&] { static_cast<void>(build()); }, throws_diagnostic<diagnostic_t>(nested_failure));
}

struct interior_scalar_case_t
{
    char const* name;
    float_t scale;
    float_t output;
    shaping::curve_evaluation_error_t reason;
};

interior_scalar_case_t const interior_scalar_cases[] = {
    {"nan", 1.0, common_output_builder_failure_test_t::nan_value, shaping::curve_evaluation_error_t::nan},
    {"scale_overflow", 2.0, common_output_builder_failure_test_t::max_value,
        shaping::curve_evaluation_error_t::positive_infinite_primal},
    {"contracted_nested_overflow", 0.5, common_output_builder_failure_test_t::inf_value,
        shaping::curve_evaluation_error_t::positive_infinite_primal},
};

struct interior_scalar_failure_test_t : common_output_builder_failure_test_t, WithParamInterface<interior_scalar_case_t>
{};

TEST_P(interior_scalar_failure_test_t, valid_endpoints_do_not_hide_interior_failure)
{
    config.scale.output.value(GetParam().scale);
    auto const curve = build_with_valid_endpoints();
    EXPECT_CALL(mock_curve, scalar(midpoint)).WillOnce(Return(GetParam().output));
    EXPECT_THAT([&] { static_cast<void>(curve(midpoint)); },
        throws_diagnostic<diagnostic_t>(validation_failure(GetParam().reason)));
}

INSTANTIATE_TEST_SUITE_P(outputs, interior_scalar_failure_test_t, ValuesIn(interior_scalar_cases),
    test_name_generator_t<interior_scalar_case_t>{});

TEST_F(common_output_builder_failure_test_t, finite_jet_primal_does_not_hide_tangent_overflow_from_scale)
{
    config.scale.output.value(2.0);
    auto const curve = build_with_valid_endpoints();
    auto const input = jet_t{midpoint, 1.0};
    EXPECT_CALL(mock_curve, jet(input)).WillOnce(Return(jet_t{3.0, max_value}));
    EXPECT_THAT([&] { static_cast<void>(curve(input)); },
        throws_diagnostic<diagnostic_t>(validation_failure(shaping::curve_evaluation_error_t::nonfinite_derivative)));
}

} // namespace
} // namespace crv::model::construction
