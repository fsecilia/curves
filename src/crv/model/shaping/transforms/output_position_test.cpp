// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "output_position.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <utility>

namespace crv::shaping::transforms {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using sut_t = output_position_t<scalar_t>;

[[nodiscard]] auto construct_sut(scalar_t source_level, scalar_t target_level) -> sut_t
{
    return std::move(sut_t::construct(source_level, target_level)).value();
}

TEST(shaping_transforms_output_position_test_t, translates_source_level_to_target_level)
{
    EXPECT_EQ(construct_sut(3.0, 7.0).apply(3.0), 7.0);
}

TEST(shaping_transforms_output_position_test_t, translates_relative_output)
{
    EXPECT_EQ(construct_sut(0.0, -2.0).apply(5.0), 3.0);
}

TEST(shaping_transforms_output_position_test_t, preserves_small_fixed_target_exactly)
{
    auto const target = scalar_t{1e-12};
    EXPECT_EQ(construct_sut(999000.0, target).apply(999000.0), target);
}

TEST(shaping_transforms_output_position_test_t, leaves_jet_tangent_unchanged)
{
    EXPECT_EQ(construct_sut(3.0, 7.0).apply(jet_t{5.0, 11.0}), (jet_t{9.0, 11.0}));
}

TEST(shaping_transforms_output_position_test_t, rejects_nonfinite_source_level)
{
    EXPECT_EQ(sut_t::construct(std::numeric_limits<scalar_t>::infinity(), 0.0),
        std::unexpected{output_position_error_t::source_level_not_finite});
}

TEST(shaping_transforms_output_position_test_t, rejects_nonfinite_target_level)
{
    EXPECT_EQ(sut_t::construct(0.0, std::numeric_limits<scalar_t>::quiet_NaN()),
        std::unexpected{output_position_error_t::target_level_not_finite});
}

TEST(shaping_transforms_output_position_test_t, translates_to_negative_output)
{
    EXPECT_EQ(construct_sut(5.0, 0.0).apply(3.0), -2.0);
}

struct shaping_transforms_output_position_limits_test_t : Test
{
    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
};

TEST_F(shaping_transforms_output_position_limits_test_t, overflowing_subtraction_stays_infinite_despite_cancellation)
{
    EXPECT_EQ(construct_sut(-max_value, -max_value).apply(max_value), inf_value);
}

TEST_F(shaping_transforms_output_position_limits_test_t, negative_overflowing_subtraction_stays_infinite)
{
    EXPECT_EQ(construct_sut(max_value, max_value).apply(-max_value), -inf_value);
}

TEST_F(shaping_transforms_output_position_limits_test_t, overflowing_addition_gives_infinity)
{
    EXPECT_EQ(construct_sut(0.0, max_value).apply(max_value), inf_value);
}

TEST_F(shaping_transforms_output_position_limits_test_t, preserves_positive_infinity_below_source)
{
    EXPECT_EQ(construct_sut(max_value, -max_value).apply(inf_value), inf_value);
}

TEST_F(shaping_transforms_output_position_limits_test_t, preserves_negative_infinity)
{
    EXPECT_EQ(construct_sut(-max_value, max_value).apply(-inf_value), -inf_value);
}

TEST_F(shaping_transforms_output_position_limits_test_t, preserves_nan)
{
    EXPECT_THAT(construct_sut(3.0, 7.0).apply(nan_value), IsNan());
}

TEST_F(shaping_transforms_output_position_limits_test_t, jet_primal_overflow_leaves_tangent_unchanged)
{
    EXPECT_EQ(construct_sut(0.0, max_value).apply(jet_t{max_value, 11.0}), (jet_t{inf_value, 11.0}));
}

TEST_F(shaping_transforms_output_position_limits_test_t, preserves_infinite_jet_tangent)
{
    EXPECT_EQ(construct_sut(3.0, 7.0).apply(jet_t{5.0, inf_value}), (jet_t{9.0, inf_value}));
}

} // namespace
} // namespace crv::shaping::transforms
