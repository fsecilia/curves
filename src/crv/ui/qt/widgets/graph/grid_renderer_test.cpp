// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "grid_renderer.hpp"
#include <crv/test/test.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QPicture>
#include <limits>

namespace crv {
namespace {

struct grid_domain_case_t
{
    char const* name;
    QRectF domain;
};

struct grid_renderer_test_t : TestWithParam<grid_domain_case_t>
{
    test_app_t const& test_app = test_app_t::instance();
    QRectF const screen{0.0, 0.0, 640.0, 480.0};
    QPicture picture;
    grid_renderer_t sut;
};

// A tick step smaller than the spacing between adjacent coordinates cannot advance, so drawing must still end.
TEST_P(grid_renderer_test_t, finishes_drawing)
{
    {
        auto painter = QPainter{&picture};
        sut.draw(&painter, screen, GetParam().domain);
    }

    EXPECT_FALSE(picture.isNull());
}

constexpr auto far = 1e300;
constexpr auto infinity = std::numeric_limits<float_t>::infinity();
grid_domain_case_t const grid_domain_cases[] = {
    {"default", {0.0, 0.0, 15.0, 15.0}},
    {"step_lost_in_x", {far, 0.0, 15.0, 15.0}},
    {"step_lost_in_negative_x", {-far, 0.0, 15.0, 15.0}},
    {"step_lost_in_y", {0.0, far, 15.0, 15.0}},
    {"infinite_x", {infinity, 0.0, 15.0, 15.0}},
    {"infinite_width", {0.0, 0.0, infinity, 15.0}},
};
INSTANTIATE_TEST_SUITE_P(
    domains, grid_renderer_test_t, ValuesIn(grid_domain_cases), test_name_generator_t<grid_domain_case_t>{});

} // namespace
} // namespace crv
