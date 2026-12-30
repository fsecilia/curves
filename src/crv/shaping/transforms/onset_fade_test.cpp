// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "onset_fade.hpp"
#include <crv/math/abs.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::shaping::transforms {
namespace {

struct shaping_transforms_onset_fade_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using sut_t = onset_fade_t<scalar_t>;

    static constexpr auto max_width = sut_t::max_width;
    static constexpr auto support_limit = scalar_t{256};
    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();

    static auto below(scalar_t x) -> scalar_t { return std::nextafter(x, scalar_t{0}); }
    static auto above(scalar_t x) -> scalar_t { return std::nextafter(x, std::numeric_limits<scalar_t>::max()); }
};

// --------------------------------------------------------------------------------------------------------------------
// construction
// --------------------------------------------------------------------------------------------------------------------

struct onset_fade_rejection_case_t
{
    char const* name;
    float_t begin;
    float_t support_limit;
    onset_fade_error_t error;
};

struct shaping_transforms_onset_fade_rejection_test_t : shaping_transforms_onset_fade_test_t,
                                                        WithParamInterface<onset_fade_rejection_case_t>
{};

TEST_P(shaping_transforms_onset_fade_rejection_test_t, reports_error)
{
    EXPECT_EQ(sut_t::construct(GetParam().begin, GetParam().support_limit), std::unexpected{GetParam().error});
}

onset_fade_rejection_case_t const onset_fade_rejection_cases[] = {
    {"begin_nan", shaping_transforms_onset_fade_test_t::nan_value, 256.0, onset_fade_error_t::begin_not_finite},
    {"begin_infinite", shaping_transforms_onset_fade_test_t::inf_value, 256.0, onset_fade_error_t::begin_not_finite},
    {"begin_negative", -1.0, 256.0, onset_fade_error_t::begin_negative},
    {"limit_nan", 1.0, shaping_transforms_onset_fade_test_t::nan_value, onset_fade_error_t::support_limit_not_finite},
    {"limit_infinite", 1.0, shaping_transforms_onset_fade_test_t::inf_value,
        onset_fade_error_t::support_limit_not_finite},
    {"limit_zero", 1.0, 0.0, onset_fade_error_t::support_limit_not_positive},
    {"limit_negative", 1.0, -1.0, onset_fade_error_t::support_limit_not_positive},
    // the width is half of the distance to the next scalar, so the end rounds back to begin
    {"width_lost_in_begin", 0x1p44, 256.0, onset_fade_error_t::support_not_representable},
    {"width_lost_before_limit", 0x1p44, 0x1p45, onset_fade_error_t::support_not_representable},
};
INSTANTIATE_TEST_SUITE_P(cases, shaping_transforms_onset_fade_rejection_test_t, ValuesIn(onset_fade_rejection_cases),
    test_name_generator_t<onset_fade_rejection_case_t>{});

struct onset_fade_support_case_t
{
    char const* name;
    float_t begin;
    float_t end;
};

struct shaping_transforms_onset_fade_support_test_t : shaping_transforms_onset_fade_test_t,
                                                      WithParamInterface<onset_fade_support_case_t>
{};

TEST_P(shaping_transforms_onset_fade_support_test_t, publishes_both_ends)
{
    auto const sut = sut_t::construct(GetParam().begin, support_limit);
    ASSERT_TRUE(sut);
    EXPECT_EQ(sut->critical_points(), (std::vector<scalar_t>{GetParam().begin, GetParam().end}));
}

onset_fade_support_case_t const onset_fade_support_cases[] = {
    {"at_origin", 0.0, 0x1p-9},
    {"interior", 2.0, 2.0 + 0x1p-9},
    {"touches_limit", 256.0 - 0x1p-9, 256.0},
    {"shortened_by_limit", 256.0 - 0x1p-10, 256.0},
    {"last_scalar_before_limit", 0x1.fffffffffffffp7, 256.0},
    {"at_limit", 256.0, 256.0 + 0x1p-9},
    {"beyond_limit", 300.0, 300.0 + 0x1p-9},
    {"narrowest_representable", 0x1p43, 0x1p43 + 0x1p-9},
};
INSTANTIATE_TEST_SUITE_P(cases, shaping_transforms_onset_fade_support_test_t, ValuesIn(onset_fade_support_cases),
    test_name_generator_t<onset_fade_support_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// application
// --------------------------------------------------------------------------------------------------------------------

struct shaping_transforms_onset_fade_apply_test_t : shaping_transforms_onset_fade_test_t
{
    static constexpr auto begin = scalar_t{2};
    static constexpr auto end = begin + max_width;
    static constexpr auto middle = begin + max_width / scalar_t{2};
    static constexpr auto held = scalar_t{3};
    static constexpr auto step = scalar_t{4};
    static constexpr auto slope = scalar_t{64};

    // holds, then jumps and rises in a line
    struct curve_t
    {
        auto operator()(scalar_t x) const -> scalar_t { return x <= begin ? held : held + step + slope * (x - begin); }
        auto operator()(jet_t x) const -> jet_t
        {
            return {(*this)(primal(x)), primal(x) <= begin ? scalar_t{0} : slope * tangent(x)};
        }
    };
    curve_t const curve{};

    sut_t const sut = sut_t::construct(begin, support_limit).value();
};

// at the middle of the support, the C2 transition is 1/2 and its unit slope is 15/8
TEST_F(shaping_transforms_onset_fade_apply_test_t, scales_departure_at_middle)
{
    auto const departure = curve(middle) - held;
    EXPECT_EQ(sut.apply(curve, middle), held + departure / 2);
}

TEST_F(shaping_transforms_onset_fade_apply_test_t, applies_product_rule_at_middle)
{
    auto const departure = curve(middle) - held;
    auto const expected = slope / 2 + departure * scalar_t{1.875} / max_width;
    EXPECT_EQ(sut.apply(curve, jet_t{middle, 1.0}), (jet_t{held + departure / 2, expected}));
}

TEST_F(shaping_transforms_onset_fade_apply_test_t, slope_scales_with_input_tangent)
{
    EXPECT_EQ(sut.apply(curve, jet_t{middle, 3.0}).df, 3 * sut.apply(curve, jet_t{middle, 1.0}).df);
}

// a jump of 4 leaves the hold as 40*u^3, so 1/1024 of the support admits under 1e-7 of it
TEST_F(shaping_transforms_onset_fade_apply_test_t, flattens_jump_at_begin)
{
    auto const u = scalar_t{0x1p-10};
    EXPECT_NEAR(sut.apply(curve, begin + u * max_width) - held, 10 * step * u * u * u, 1e-9);
}

TEST_F(shaping_transforms_onset_fade_apply_test_t, meets_value_at_end)
{
    EXPECT_NEAR(sut.apply(curve, below(end)), curve(end), 1e-12);
}

TEST_F(shaping_transforms_onset_fade_apply_test_t, meets_slope_at_end)
{
    EXPECT_NEAR(sut.apply(curve, jet_t{below(end), 1.0}).df, slope, 1e-9);
}

TEST_F(shaping_transforms_onset_fade_apply_test_t, preserves_nan_inside_support)
{
    auto const invalid = [](scalar_t x) { return x <= begin ? held : nan_value; };
    EXPECT_TRUE(std::isnan(sut.apply(invalid, above(begin))));
}

struct onset_fade_outside_case_t
{
    char const* name;
    float_t input;
};

struct shaping_transforms_onset_fade_outside_test_t : shaping_transforms_onset_fade_apply_test_t,
                                                      WithParamInterface<onset_fade_outside_case_t>
{};

TEST_P(shaping_transforms_onset_fade_outside_test_t, scalar_is_unchanged)
{
    EXPECT_EQ(sut.apply(curve, GetParam().input), curve(GetParam().input));
}

TEST_P(shaping_transforms_onset_fade_outside_test_t, jet_is_unchanged)
{
    auto const input = jet_t{GetParam().input, 3.0};
    EXPECT_EQ(sut.apply(curve, input), curve(input));
}

onset_fade_outside_case_t const onset_fade_outside_cases[] = {
    {"origin", 0.0},
    {"begin", 2.0},
    {"end", 2.0 + 0x1p-9},
    {"beyond", 100.0},
};
INSTANTIATE_TEST_SUITE_P(cases, shaping_transforms_onset_fade_outside_test_t, ValuesIn(onset_fade_outside_cases),
    test_name_generator_t<onset_fade_outside_case_t>{});

// compares the slope with a central difference of the value
struct shaping_transforms_onset_fade_slope_test_t : shaping_transforms_onset_fade_apply_test_t,
                                                    WithParamInterface<float_t>
{};

TEST_P(shaping_transforms_onset_fade_slope_test_t, matches_value)
{
    auto const x = begin + GetParam() * max_width;
    auto const h = max_width * scalar_t{0x1p-12};
    auto const expected = (sut.apply(curve, x + h) - sut.apply(curve, x - h)) / (2 * h);
    EXPECT_NEAR(sut.apply(curve, jet_t{x, 1.0}).df, expected, 1e-5 * step / max_width);
}

INSTANTIATE_TEST_SUITE_P(positions, shaping_transforms_onset_fade_slope_test_t, Values(0.1, 0.3, 0.7, 0.9));

} // namespace
} // namespace crv::shaping::transforms
