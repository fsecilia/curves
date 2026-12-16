// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "output_scale.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <utility>

namespace crv::shaping::transforms {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using sut_t = output_scale_t<scalar_t>;

[[nodiscard]] auto construct_sut(scalar_t scale) -> sut_t
{
    return std::move(sut_t::construct(scale)).value();
}

TEST(shaping_transforms_output_scale_test_t, scales_scalar)
{
    EXPECT_EQ(construct_sut(2.5).apply(4.0), 10.0);
}

TEST(shaping_transforms_output_scale_test_t, identity_scale_leaves_scalar_unchanged)
{
    EXPECT_EQ(construct_sut(1.0).apply(4.0), 4.0);
}

TEST(shaping_transforms_output_scale_test_t, fractional_scale_contracts_scalar)
{
    EXPECT_EQ(construct_sut(0.5).apply(4.0), 2.0);
}

TEST(shaping_transforms_output_scale_test_t, scales_jet_primal_and_tangent)
{
    EXPECT_EQ(construct_sut(2.0).apply(jet_t{3.0, 5.0}), (jet_t{6.0, 10.0}));
}

TEST(shaping_transforms_output_scale_test_t, rejects_zero_scale)
{
    EXPECT_EQ(sut_t::construct(0.0), std::unexpected{output_scale_error_t::scale_not_positive});
}

TEST(shaping_transforms_output_scale_test_t, rejects_negative_scale)
{
    EXPECT_EQ(sut_t::construct(-1.0), std::unexpected{output_scale_error_t::scale_not_positive});
}

TEST(shaping_transforms_output_scale_test_t, rejects_nonfinite_scale)
{
    EXPECT_EQ(sut_t::construct(std::numeric_limits<scalar_t>::infinity()),
        std::unexpected{output_scale_error_t::scale_not_finite});
}

struct shaping_transforms_output_scale_limits_test_t : Test
{
    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto boundary = max_value / scalar_t{2};

    sut_t const doubling = construct_sut(2.0);
    sut_t const halving = construct_sut(0.5);
};

TEST_F(shaping_transforms_output_scale_limits_test_t, reaches_largest_finite_output)
{
    EXPECT_EQ(doubling.apply(boundary), max_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, reaches_lowest_finite_output)
{
    EXPECT_EQ(doubling.apply(-boundary), -max_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, positive_overflow_gives_positive_infinity)
{
    EXPECT_EQ(doubling.apply(std::nextafter(boundary, max_value)), inf_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, negative_overflow_gives_negative_infinity)
{
    EXPECT_EQ(doubling.apply(std::nextafter(-boundary, -max_value)), -inf_value);
}

// max / scale rounds up here, so comparing against that quotient would miss the overflow.
TEST_F(shaping_transforms_output_scale_limits_test_t, overflow_is_visible_when_quotient_boundary_rounds_up)
{
    auto const scale = scalar_t{0x1.de3e04415dfd8p+9};
    auto const output = scalar_t{0x1.1211ff8299ce2p+1014};
    ASSERT_LE(output, max_value / scale);
    EXPECT_EQ(construct_sut(scale).apply(output), inf_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, contraction_preserves_positive_infinity)
{
    EXPECT_EQ(halving.apply(inf_value), inf_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, contraction_preserves_negative_infinity)
{
    EXPECT_EQ(halving.apply(-inf_value), -inf_value);
}

TEST_F(shaping_transforms_output_scale_limits_test_t, contraction_preserves_nan)
{
    EXPECT_THAT(halving.apply(nan_value), IsNan());
}

TEST_F(shaping_transforms_output_scale_limits_test_t, jet_tangent_overflows_independently_of_primal)
{
    EXPECT_EQ(doubling.apply(jet_t{3.0, max_value}), (jet_t{6.0, inf_value}));
}

TEST_F(shaping_transforms_output_scale_limits_test_t, contraction_preserves_infinite_jet_tangent)
{
    EXPECT_EQ(halving.apply(jet_t{3.0, inf_value}), (jet_t{1.5, inf_value}));
}

} // namespace
} // namespace crv::shaping::transforms
