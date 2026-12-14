// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "pipeline.hpp"
#include <crv/test/test.hpp>
#include <array>

namespace crv {
namespace {

struct pipeline_test_t : Test
{
    using sut_t = pipeline_t;
    using mode_t = sut_t::mode_t;
    using config_t = sut_t::config_t;
    using state_t = sut_t::state_t;
    using gain_t = sut_t::gain_t;
    using speed_t = gain_t::x_t;
    using gain_value_t = gain_t::y_t;
    using duration_t = sut_t::duration_t;
    using timestamp_t = sut_t::timestamp_t;
    using output_transform_t = pipeline::output_transform_t<gain_value_t>;
    using output_t = output_transform_t::out_t;
    using residual_t = pipeline::residual_accumulator_t<output_t>::residual_t;

    sut_t sut{};

    auto set_mode(mode_t value) noexcept -> void
    {
        sut.commit_configuration([&](config_t&, gain_t&, state_t&, mode_t& mode) noexcept { mode = value; });
    }

    struct numerical_state_snapshot_t
    {
        bool timer_initialized;
        timestamp_t previous_timestamp;
        speed_t filtered_speed;
        residual_t x_residual;
        residual_t y_residual;
        gain_t::hint_t gain_hint;

        auto operator==(numerical_state_snapshot_t const&) const noexcept -> bool = default;
    };

    auto numerical_state(state_t const& state) const noexcept -> numerical_state_snapshot_t
    {
        return {
            .timer_initialized = state.timer.initialized(),
            .previous_timestamp = state.timer.previous_timestamp(),
            .filtered_speed = state.speed_filter.output(),
            .x_residual = state.accumulator.x_residual(),
            .y_residual = state.accumulator.y_residual(),
            .gain_hint = state.gain_hint,
        };
    }

    // seeds nondefault history without running a report through the orchestrator
    auto seed_history() -> void
    {
        sut.commit_configuration([&](config_t&, gain_t&, state_t& state, mode_t&) noexcept {
            static_cast<void>(state.timer(1'000'000));
            static_cast<void>(state.speed_filter(speed_t{3}, duration_t{1}, duration_t{10}));
            auto const reservation = state.accumulator.reserve(output_t::literal(3), output_t::literal(-5));
            ASSERT_TRUE(reservation.valid);
            state.accumulator.commit(reservation);
            state.gain_hint = {.segment_index = 1, .leaf_origin = speed_t{2}, .leaf_end = speed_t{4}};
            ASSERT_TRUE(state.timer.initialized());
            ASSERT_NE(state.speed_filter.output(), speed_t{});
            ASSERT_NE(state.accumulator.x_residual().value, 0);
            ASSERT_NE(state.accumulator.y_residual().value, 0);
        });
    }
};

TEST_F(pipeline_test_t, bypass_unconfigured_preserves_mode)
{
    sut.bypass();

    EXPECT_EQ(sut.mode(), mode_t::unconfigured);
}

TEST_F(pipeline_test_t, bypass_active_enters_bypassed_mode)
{
    set_mode(mode_t::active);

    sut.bypass();

    EXPECT_EQ(sut.mode(), mode_t::bypassed);
}

TEST_F(pipeline_test_t, bypass_active_clears_all_numerical_history)
{
    set_mode(mode_t::active);
    ASSERT_NO_FATAL_FAILURE(seed_history());

    sut.bypass();

    sut.commit_configuration([&](config_t&, gain_t&, state_t& state, mode_t&) noexcept {
        auto const fresh = state_t{};
        EXPECT_EQ(numerical_state(state), numerical_state(fresh));
    });
}

TEST_F(pipeline_test_t, repeated_bypass_preserves_bypassed_mode)
{
    set_mode(mode_t::active);
    sut.bypass();

    sut.bypass();

    EXPECT_EQ(sut.mode(), mode_t::bypassed);
}

struct configured_pipeline_test_t : pipeline_test_t, WithParamInterface<pipeline_t::mode_t>
{
    struct config_snapshot_t
    {
        sut_t::velocity_scale_t velocity_scale;
        duration_t half_life;
        output_transform_t::matrix_t matrix;
        sut_t::output_scale_t output_scale;

        auto operator==(config_snapshot_t const&) const noexcept -> bool = default;
    };

    auto config_snapshot(config_t const& config) const noexcept -> config_snapshot_t
    {
        return {
            .velocity_scale = config.velocity_scale,
            .half_life = config.half_life,
            .matrix = config.output_transform.matrix,
            .output_scale = config.output_transform.output_scale,
        };
    }

    struct gain_snapshot_t
    {
        int_t segment_count;
        speed_t x_max;
        gain_t::segment_t::unpacked_segment_t first_segment;
        gain_t::segment_t::unpacked_segment_t second_segment;
        gain_t::extended_tangent_t::unpacked_field_t slope;
        gain_value_t y0;
        speed_t x_max_delta;
        speed_t first_segment_end;

        auto operator==(gain_snapshot_t const&) const noexcept -> bool = default;
    };

    auto gain_snapshot(gain_t const& gain) const noexcept -> gain_snapshot_t
    {
        return {
            .segment_count = gain.segment_locator.segment_count(),
            .x_max = gain.segment_locator.x_max(),
            .first_segment = gain.segments[0].unpacked_segment(),
            .second_segment = gain.segments[1].unpacked_segment(),
            .slope = gain.extend_final_tangent.slope,
            .y0 = gain.extend_final_tangent.y0,
            .x_max_delta = gain.extend_final_tangent.x_max_delta,
            .first_segment_end = gain.segment_locator.segment_end(0),
        };
    }
};

pipeline_t::mode_t const configured_modes[] = {pipeline_t::mode_t::active, pipeline_t::mode_t::bypassed};
INSTANTIATE_TEST_SUITE_P(configured_modes, configured_pipeline_test_t, ValuesIn(configured_modes));

TEST_P(configured_pipeline_test_t, bypass_preserves_installed_configuration)
{
    auto config = config_t{};
    config.velocity_scale = sut_t::velocity_scale_t{3};
    config.half_life = duration_t{7};
    config.output_transform.matrix[1][1] = output_transform_t::coefficient_t{2};
    config.output_transform.output_scale = sut_t::output_scale_t{5};
    sut.commit_configuration([&](config_t& installed, gain_t&, state_t&, mode_t& mode) noexcept {
        installed = config;
        mode = GetParam();
    });

    sut.bypass();

    sut.commit_configuration([&](config_t& installed, gain_t&, state_t&, mode_t&) noexcept {
        EXPECT_EQ(config_snapshot(installed), config_snapshot(config));
    });
}

TEST_P(configured_pipeline_test_t, bypass_preserves_installed_gain)
{
    using locator_t = gain_t::segment_locator_t;
    using segment_t = gain_t::segment_t;
    auto gain = gain_t{};
    auto keys = std::array<speed_t, locator_t::total_key_count>{};
    keys.fill(speed_t{4});
    keys.front() = speed_t{2};
    gain.segment_locator = locator_t{keys, speed_t{4}, 2};
    gain.segments[0] = segment_t{segment_t::packed_segment_t{.d = 3, .c = 5, .b = 7, .g0 = gain_value_t{2}}};
    gain.segments[1] = segment_t{segment_t::packed_segment_t{.d = 11, .c = 13, .b = 17, .g0 = gain_value_t{3}}};
    gain.extend_final_tangent
        = {.slope = {.significand = 1, .shift = 3}, .y0 = gain_value_t{3}, .x_max_delta = speed_t{5}};
    sut.commit_configuration([&](config_t&, gain_t& installed, state_t&, mode_t& mode) noexcept {
        installed = gain;
        mode = GetParam();
    });

    sut.bypass();

    sut.commit_configuration([&](config_t&, gain_t& installed, state_t&, mode_t&) noexcept {
        EXPECT_EQ(gain_snapshot(installed), gain_snapshot(gain));
    });
}

} // namespace
} // namespace crv
