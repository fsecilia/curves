// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "approximant.hpp"
#include <crv/math/fixed/fixed.hpp>
#include <crv/test/test.hpp>

namespace crv::spline {
namespace {

//
// approximant_t
//

struct spline_approximant_test_t : Test
{
    using scalar_t = float_t;
    using x_t = fixed_t<int64_t, 52>;
    using y_t = fixed_t<int64_t, 53>;

    struct segment_t
    {
        using x_t = x_t;
        constexpr auto operator()(x_t x, x_t x0) const noexcept -> y_t { return y_t::convert((x - x0) * 7); }
    };

    using sut_t = approximant_t<scalar_t, segment_t>;

    auto test(x_t x0, x_t x, scalar_t y_expected) const noexcept -> void
    {
        sut_t const sut{segment_t{}, x0};

        auto const y_actual = sut(x);

        EXPECT_DOUBLE_EQ(y_expected, y_actual);
    }
};

TEST_F(spline_approximant_test_t, evaluates_with_scale_and_offset)
{
    test(x_t{2}, x_t{5}, 21.0);
}

TEST_F(spline_approximant_test_t, preserves_fractional_fixed_coordinate)
{
    test(x_t{2}, to_fixed<x_t>(5.25), 22.75);
}

TEST_F(spline_approximant_test_t, preserves_input_below_hosted_coordinate_resolution)
{
    auto const x0 = x_t{128};
    auto const quantum = x_t::literal(1);
    test(x0, x0 + quantum, 7.0 * from_fixed<scalar_t>(quantum));
}

//
// approximant_factory_t
//

namespace approximant_factory_tests {

struct approximant_t
{
    using segment_t = int_t;
    using x_t = int_t;

    segment_t segment;
    x_t x0;

    constexpr auto operator==(approximant_t const&) const noexcept -> bool = default;
};
using sut_t = approximant_factory_t<approximant_t>;
constexpr auto sut = sut_t{};

constexpr auto segment = 5;
constexpr auto x0 = 7;

static_assert(approximant_t{.segment = segment, .x0 = x0} == sut(segment, x0));

} // namespace approximant_factory_tests

} // namespace
} // namespace crv::spline
