// SPDX-License-Identifier: MIT

/// \file
/// \brief builds every registered curve with the production stages and passes it to different consumers
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_curve_builder.hpp"
#include <crv/math/jet/jet.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/continuity.hpp>
#include <array>
#include <expected>
#include <functional>
#include <gmock/gmock.h>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace crv::model::construction {
namespace {

struct authored_curve_builder_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using interpretation_t = curves::curve_interpretation_t;
    using input_builder_t = common_input_builder_t<scalar_t>;
    using output_builder_t = common_output_builder_t<scalar_t>;
    using sut_t = authored_curve_builder_t<scalar_t, curve_admitter_t, authored_curve_factory_t<scalar_t>,
        input_builder_t, output_builder_t>;
    using error_t = sut_t::error_t;

    static constexpr auto domain_end = scalar_t{256};
    static constexpr auto inputs = std::array<scalar_t, 6>{0, 0.125, 1, 5, 40, domain_end};

    template <typename config_t>
    using terminal_curve_t = output_builder_t::shaped_curve_t<
        shaping::curve_evaluator_t<input_builder_t::shaped_curve_t<typename config_t::template curve_t<scalar_t>>>>;
    using terminal_curves_t = tuple::transform_t<curve_configs_t, terminal_curve_t>;

    struct samples_t
    {
        std::size_t curve_index; // position of the concrete curve type in terminal_curves_t
        interpretation_t interpretation;
        std::array<scalar_t, inputs.size()> values;
        std::array<scalar_t, inputs.size()> derivatives;

        auto operator==(samples_t const&) const noexcept -> bool = default;
    };

    // samples a curve in place, and compiles only for a concrete terminal type
    struct sampler_t
    {
        template <typename curve_t>
        auto operator()(curve_t const& curve, interpretation_t interpretation) const -> samples_t
        {
            auto result = samples_t{
                .curve_index = tuple::index_v<curve_t, terminal_curves_t>,
                .interpretation = interpretation,
                .values = {},
                .derivatives = {},
            };
            for (auto index = std::size_t{}; index < inputs.size(); ++index)
            {
                result.values[index] = curve(inputs[index]);

                // a derivative at the origin need not exist
                if (index > 0) result.derivatives[index] = tangent(curve(jet_t{inputs[index], 1}));
            }
            return result;
        }
    };

    // keeps a curve beyond the call, and returns a function that samples it
    struct retainer_t
    {
        template <typename curve_t>
        auto operator()(curve_t curve, interpretation_t interpretation) const -> std::function<samples_t()>
        {
            return [curve = std::move(curve), interpretation] { return sampler_t{}(curve, interpretation); };
        }
    };

    sut_t const sut{
        .admit_curves = {},
        .create_curve = {},
        .shape_input = {},
        .shape_curve = {.negative_output_tolerance = 1e-6},
    };

    template <typename consumer_t> auto build(curves_t const& curves, consumer_t const& consumer) const
    {
        using result_t = std::expected<
            std::invoke_result_t<consumer_t const&, std::tuple_element_t<0, terminal_curves_t>, interpretation_t>,
            error_t>;
        return sut(
            curves, domain_end,
            [&](auto curve, interpretation_t interpretation) -> result_t {
                return consumer(std::move(curve), interpretation);
            },
            [](error_t const& error) -> result_t { return std::unexpected{error}; });
    }
};

//
// supported configs
//

struct common_shaping_t
{
    char const* name;
    float_t input_scale;
    float_t output_scale;
    anchor_mode_t mode;
    float_t height;
};

// The input scales are powers of 2, so scaling a slope by one of them by hand does not round.
common_shaping_t const common_shapings[] = {
    {"default_shaping", 1.0, 1.0, anchor_mode_t::offset, 0.0},
    {"output_scale", 1.0, 2.5, anchor_mode_t::offset, 0.0},
    {"relative_offset_after_scale", 1.0, 2.5, anchor_mode_t::offset, 0.75},
    {"negative_relative_offset", 1.0, 1.0, anchor_mode_t::offset, -0.25},
    {"fixed_anchor", 1.0, 1.0, anchor_mode_t::fixed, 0.75},
    {"fixed_anchor_after_scale", 1.0, 2.5, anchor_mode_t::fixed, 0.75},
    {"fixed_anchor_at_zero", 1.0, 2.5, anchor_mode_t::fixed, 0.0},
    {"input_scale_below_one", 0.25, 1.0, anchor_mode_t::offset, 0.0},
    {"input_scale_above_one", 4.0, 1.0, anchor_mode_t::offset, 0.0},
    {"input_scale_before_output_scale", 4.0, 2.5, anchor_mode_t::offset, 0.0},
    {"input_scale_before_relative_offset", 0.25, 2.5, anchor_mode_t::offset, 0.75},
    {"input_scale_before_fixed_anchor", 4.0, 2.5, anchor_mode_t::fixed, 0.75},
};

curve_id_t const registered_curves[]
    = {curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp};
static_assert(std::size(registered_curves) == curves_count, "update registered_curves");

struct authored_curve_builder_supported_config_test_t
    : authored_curve_builder_integration_test_t,
      WithParamInterface<std::tuple<curve_id_t, curves::curve_interpretation_t, common_shaping_t>>
{
    curves_t curves;

    authored_curve_builder_supported_config_test_t()
    {
        auto const& [curve_id, interpretation, shaping] = GetParam();
        curves.active.value(curve_id);
        visit_active([&](auto& config) {
            config.interpretation.value(interpretation);
            config.common.scale.input.value(shaping.input_scale);
            config.common.scale.output.value(shaping.output_scale);
            config.common.anchor.mode.value(shaping.mode);
            config.common.anchor.height.value(shaping.height);
        });
    }

    auto visit_active(auto const& visitor) -> void
    {
        tuple::visit_at(curves.configs, static_cast<std::size_t>(curves.active.value()), visitor);
    }

    // applies the authored shaping by hand to the curve that the specific config describes
    auto expected_samples() -> samples_t
    {
        auto const& [curve_id, interpretation, shaping] = GetParam();
        auto result = samples_t{.curve_index = static_cast<std::size_t>(curve_id),
            .interpretation = interpretation,
            .values = {},
            .derivatives = {}};
        visit_active([&](auto const& config) {
            auto const curve = authored_curve_factory_t<scalar_t>{}(config.specific).value();
            auto const input_scale = shaping.input_scale;
            auto const output_scale = shaping.output_scale;
            auto const origin = shaping.mode == anchor_mode_t::fixed ? output_scale * curve(scalar_t{0}) : scalar_t{0};
            for (auto index = std::size_t{}; index < inputs.size(); ++index)
            {
                auto const input = input_scale * inputs[index];
                result.values[index] = (output_scale * curve(input) - origin) + shaping.height;
                if (index > 0)
                {
                    result.derivatives[index] = output_scale * (input_scale * tangent(curve(jet_t{input, 1})));
                }
            }
        });
        return result;
    }
};

TEST_P(authored_curve_builder_supported_config_test_t, delivers_shaped_curve_and_interpretation)
{
    EXPECT_EQ(build(curves, sampler_t{}), expected_samples());
}

// a consumer that keeps the curve gets the same function, which no longer depends on the config
TEST_P(authored_curve_builder_supported_config_test_t, delivers_curve_that_outlives_its_config)
{
    auto const expected = expected_samples();
    auto const retained = build(curves, retainer_t{});
    curves = {};

    ASSERT_TRUE(retained);
    EXPECT_EQ((*retained)(), expected);
}

INSTANTIATE_TEST_SUITE_P(configs, authored_curve_builder_supported_config_test_t,
    Combine(ValuesIn(registered_curves),
        Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity),
        ValuesIn(common_shapings)));

//
// rejected configs
//

struct rejected_config_t
{
    char const* name;
    void (*author)(curves_t&);
    authored_curve_builder_integration_test_t::error_t error;
};

struct authored_curve_builder_rejected_config_test_t : authored_curve_builder_integration_test_t,
                                                       WithParamInterface<rejected_config_t>
{};

TEST_P(authored_curve_builder_rejected_config_test_t, reports_failure_of_first_stage_that_rejects)
{
    auto curves = curves_t{};
    GetParam().author(curves);

    auto const result = build(curves, sampler_t{});

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

auto author_missing_curve(curves_t& curves) -> void
{
    curves.active.value(curve_id_t::log_normal);
    std::get<1>(curves.configs).specific.baseline.value(2.0);
    std::get<1>(curves.configs).specific.limit.value(1.0);
}

rejected_config_t const rejected_configs[] = {
    {"invalid_curve_id", [](curves_t& curves) { curves.active.value(static_cast<curve_id_t>(99)); },
        curve_admission_error_t::curve_id},
    {"invalid_offset_continuity",
        [](curves_t& curves) {
            std::get<0>(curves.configs).common.offset.continuity.value(static_cast<transitions::continuity_t>(99));
        },
        curve_admission_error_t::offset_continuity},
    {"unsupported_shaping", [](curves_t& curves) { std::get<0>(curves.configs).common.offset.begin.value(1.0); },
        curve_admission_error_t::unsupported_shaping},
    {"missing_curve", author_missing_curve,
        authored_curve_error_t{curves::log_normal_error_t::limit_not_above_baseline}},
    {"shaping_below_zero", [](curves_t& curves) { std::get<0>(curves.configs).common.anchor.height.value(-100.0); },
        common_output_error_t::positioned_origin_negative},
    {"unsupported_shaping_of_missing_curve",
        [](curves_t& curves) {
            author_missing_curve(curves);
            std::get<1>(curves.configs).common.offset.begin.value(1.0);
        },
        curve_admission_error_t::unsupported_shaping},
    {"missing_curve_with_shaping_below_zero",
        [](curves_t& curves) {
            author_missing_curve(curves);
            std::get<1>(curves.configs).common.anchor.height.value(-100.0);
        },
        authored_curve_error_t{curves::log_normal_error_t::limit_not_above_baseline}},
};
INSTANTIATE_TEST_SUITE_P(configs, authored_curve_builder_rejected_config_test_t, ValuesIn(rejected_configs),
    test_name_generator_t<rejected_config_t>{});

} // namespace
} // namespace crv::model::construction
