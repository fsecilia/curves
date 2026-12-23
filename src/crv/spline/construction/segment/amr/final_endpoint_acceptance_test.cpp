// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "final_endpoint_acceptance.hpp"
#include <crv/test/test.hpp>
#include <cmath>
#include <expected>
#include <limits>
#include <vector>

namespace crv::spline {
namespace {

struct final_endpoint_acceptance_test_t : Test
{
    using y_t = fixed_t<int64_t, 8>;
    using scalar_t = float_t;
    using sut_t = final_endpoint_acceptance_t<y_t, scalar_t>;
    using target_t = sut_t::target_t;
    using rejection_t = final_endpoint_rejection_t;
    using result_t = sut_t::result_t;
    using limits_t = std::numeric_limits<scalar_t>;

    static constexpr auto sut = sut_t{};
    static constexpr auto y_limit = y_t{1000};
    static constexpr auto anchor = y_t{500};
    static constexpr auto encoding_not_usable = result_t{std::unexpected{rejection_t::encoding_not_usable}};
    static constexpr auto flat_target = target_t{.gain = 500.0, .transfer_derivative = 500.0};
    static constexpr auto falling_target = target_t{.gain = 500.0, .transfer_derivative = 400.0};
};

TEST_F(final_endpoint_acceptance_test_t, keeps_positive_slope)
{
    EXPECT_EQ(sut(anchor, scalar_t{1}, flat_target, y_limit), scalar_t{1});
}

TEST_F(final_endpoint_acceptance_test_t, keeps_smallest_positive_slope)
{
    EXPECT_EQ(sut(anchor, limits_t::denorm_min(), flat_target, y_limit), limits_t::denorm_min());
}

TEST_F(final_endpoint_acceptance_test_t, keeps_zero_slope)
{
    EXPECT_EQ(sut(anchor, scalar_t{0}, flat_target, y_limit), scalar_t{0});
}

// the target is only consulted to judge a negative slope
TEST_F(final_endpoint_acceptance_test_t, keeps_positive_slope_when_target_falls)
{
    EXPECT_EQ(sut(anchor, scalar_t{1}, falling_target, y_limit), scalar_t{1});
}

TEST_F(final_endpoint_acceptance_test_t, accepts_zero_anchor)
{
    EXPECT_TRUE(sut(y_t{0}, scalar_t{1}, flat_target, y_limit));
}

TEST_F(final_endpoint_acceptance_test_t, accepts_anchor_at_y_limit)
{
    EXPECT_TRUE(sut(y_limit, scalar_t{1}, flat_target, y_limit));
}

TEST_F(final_endpoint_acceptance_test_t, rejects_anchor_below_zero)
{
    EXPECT_EQ(sut(y_t{-1}, scalar_t{1}, flat_target, y_limit), encoding_not_usable);
}

TEST_F(final_endpoint_acceptance_test_t, rejects_anchor_above_y_limit)
{
    EXPECT_EQ(sut(y_t{1001}, scalar_t{1}, flat_target, y_limit), encoding_not_usable);
}

TEST_F(final_endpoint_acceptance_test_t, correctable_slope_does_not_excuse_anchor)
{
    EXPECT_EQ(sut(y_t{-1}, scalar_t{-1}, flat_target, y_limit), encoding_not_usable);
}

// a falling target is only blamed when the encoding is usable
TEST_F(final_endpoint_acceptance_test_t, unusable_anchor_outranks_falling_target)
{
    EXPECT_EQ(sut(y_t{-1}, scalar_t{-1}, falling_target, y_limit), encoding_not_usable);
}

TEST_F(final_endpoint_acceptance_test_t, nonfinite_slope_outranks_falling_target)
{
    EXPECT_EQ(sut(anchor, -limits_t::infinity(), falling_target, y_limit), encoding_not_usable);
}

TEST_F(final_endpoint_acceptance_test_t, rejects_nan_slope)
{
    EXPECT_EQ(sut(anchor, limits_t::quiet_NaN(), flat_target, y_limit), encoding_not_usable);
}

TEST_F(final_endpoint_acceptance_test_t, rejects_negative_infinite_slope)
{
    EXPECT_EQ(sut(anchor, -limits_t::infinity(), flat_target, y_limit), encoding_not_usable);
}

struct negative_slope_case_t
{
    using scalar_t = float_t;

    char const* name;
    scalar_t gain;
    scalar_t transfer_derivative;
    std::expected<scalar_t, final_endpoint_rejection_t> expected;
};

// the size of the encoded slope must not matter, so each target is judged with a small and a large one
struct final_endpoint_acceptance_negative_slope_test_t : final_endpoint_acceptance_test_t,
                                                         WithParamInterface<negative_slope_case_t>
{
    auto accept(scalar_t slope) const -> result_t
    {
        auto const target = target_t{.gain = GetParam().gain, .transfer_derivative = GetParam().transfer_derivative};
        return sut(anchor, slope, target, y_limit);
    }
};

TEST_P(final_endpoint_acceptance_negative_slope_test_t, judges_smallest_slope_by_target)
{
    EXPECT_EQ(accept(-limits_t::denorm_min()), GetParam().expected);
}

TEST_P(final_endpoint_acceptance_negative_slope_test_t, judges_largest_slope_by_target)
{
    EXPECT_EQ(accept(limits_t::lowest()), GetParam().expected);
}

// The margin is 64 epsilon, or 2^-46. At a gain of 1, a derivative of 1 - 2^-46 is exact and falls by exactly that.
auto negative_slope_cases() -> std::vector<negative_slope_case_t>
{
    using scalar_t = negative_slope_case_t::scalar_t;
    using limits_t = std::numeric_limits<scalar_t>;

    constexpr auto margin = 64 * limits_t::epsilon();
    auto const beyond = [](scalar_t boundary) { return std::nextafter(boundary, limits_t::lowest()); };
    constexpr auto falls = std::unexpected{final_endpoint_rejection_t::target_gain_falls};
    return {
        {"flat", 1.0, 1.0, 0.0},
        {"rising", 1.0, 2.0, 0.0},
        {"falls_one_ulp", 1.0, std::nextafter(1.0, 0.0), 0.0},
        {"falls_to_margin", 1.0, 1.0 - margin, 0.0},
        {"falls_beyond_margin", 1.0, beyond(1.0 - margin), falls},
        {"scaled_falls_to_margin", 512.0, 512.0 * (1.0 - margin), 0.0},
        {"scaled_falls_beyond_margin", 512.0, beyond(512.0 * (1.0 - margin)), falls},
        {"negative_gain_falls_to_margin", -1.0, -1.0 - margin, 0.0},
        {"negative_gain_falls_beyond_margin", -1.0, beyond(-1.0 - margin), falls},
        {"zero_gain_flat", 0.0, 0.0, 0.0},
        {"zero_gain_falling", 0.0, -limits_t::denorm_min(), falls},
        {"fall_overflows", limits_t::max(), limits_t::lowest(), falls},
    };
}
INSTANTIATE_TEST_SUITE_P(targets, final_endpoint_acceptance_negative_slope_test_t, ValuesIn(negative_slope_cases()),
    test_name_generator_t<negative_slope_case_t>{});

} // namespace
} // namespace crv::spline
