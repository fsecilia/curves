// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_validator.hpp"
#include <crv/pipeline/configuration/construction/config_builder.hpp>
#include <crv/test/test.hpp>

namespace crv::pipeline::configuration::construction {
namespace {

struct authored_validator_test_t : Test
{
    model::device_t device;
    model::profile_t profile;
    authored_validator_t<half_life_builder_t> sut{.build_half_life = half_life_builder_t{}};

    authored_validator_test_t() { device.dpi.value(800); }

    auto validate() const -> authored_validation_result_t { return sut(device, profile); }
};

TEST_F(authored_validator_test_t, accepts_current_nominal_model)
{
    EXPECT_TRUE(validate());
}

TEST_F(authored_validator_test_t, rejects_zero_dpi)
{
    device.dpi.value(0);
    EXPECT_EQ(validate().error, authored_validation_error_t::dpi);
}

TEST_F(authored_validator_test_t, rejects_nonpositive_output_dpi)
{
    profile.output_dpi.value(0);
    EXPECT_EQ(validate().error, authored_validation_error_t::output_dpi);
}

TEST_F(authored_validator_test_t, rejects_output_scale_beyond_runtime_capacity)
{
    device.dpi.value(1);
    profile.output_dpi.value(static_cast<int_t>(pipeline_t::max_output_scale) + 1);
    EXPECT_EQ(validate().error, authored_validation_error_t::output_dpi);
}

TEST_F(authored_validator_test_t, accepts_disabled_filter)
{
    profile.filter_halflife.value(0.0);
    EXPECT_TRUE(validate());
}

TEST_F(authored_validator_test_t, rejects_positive_half_life_that_rounds_to_zero)
{
    profile.filter_halflife.value(1e-13);
    EXPECT_EQ(validate().error, authored_validation_error_t::filter_half_life_underflow);
}

// the curve builder reports these, so that consumers without a device do too
TEST_F(authored_validator_test_t, leaves_curves_to_their_builder)
{
    profile.curves.active.value(static_cast<model::curve_id_t>(99));
    EXPECT_TRUE(validate());
}

} // namespace
} // namespace crv::pipeline::configuration::construction
