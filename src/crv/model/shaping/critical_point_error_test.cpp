// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "critical_point_error.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::shaping {
namespace {

using scalar_t = float_t;
using scalar_limits_t = std::numeric_limits<scalar_t>;

struct finite_critical_points_test_t : TestWithParam<std::vector<scalar_t>>
{};

TEST_P(finite_critical_points_test_t, accepts_finite_points)
{
    EXPECT_NO_THROW(require_finite_critical_points(GetParam(), critical_point_origin_t::curve));
}

// order, sign, and repetition are not this check's concern
std::vector<scalar_t> const finite_points[] = {
    {},
    {3, -1, 0, 3},
    {scalar_limits_t::lowest(), scalar_limits_t::denorm_min(), scalar_limits_t::max()},
};
INSTANTIATE_TEST_SUITE_P(points, finite_critical_points_test_t, ValuesIn(finite_points));

struct nonfinite_case_t
{
    char const* name;
    std::vector<scalar_t> points;
    critical_point_origin_t origin;
    critical_point_error_reason_t reason;
    std::size_t index;
};

nonfinite_case_t const nonfinite_cases[] = {
    {"nan", {scalar_limits_t::quiet_NaN()}, critical_point_origin_t::curve, critical_point_error_reason_t::nan, 0},
    {"negative_nan", {-scalar_limits_t::quiet_NaN()}, critical_point_origin_t::nested,
        critical_point_error_reason_t::nan, 0},
    {"positive_infinity", {scalar_limits_t::infinity()}, critical_point_origin_t::structural,
        critical_point_error_reason_t::positive_infinity, 0},
    {"negative_infinity", {-scalar_limits_t::infinity()}, critical_point_origin_t::transformed,
        critical_point_error_reason_t::negative_infinity, 0},
    {"first_of_several", {7, -1, scalar_limits_t::infinity(), scalar_limits_t::quiet_NaN()},
        critical_point_origin_t::curve, critical_point_error_reason_t::positive_infinity, 2},
};

struct nonfinite_critical_points_test_t : TestWithParam<nonfinite_case_t>
{};

TEST_P(nonfinite_critical_points_test_t, reports_first_invalid_point)
{
    auto const& test_case = GetParam();
    auto const expected
        = critical_point_error_t{.reason = test_case.reason, .origin = test_case.origin, .index = test_case.index};

    EXPECT_THAT([&] { require_finite_critical_points(test_case.points, test_case.origin); },
        Throws<critical_point_error_t>(Eq(expected)));
}

INSTANTIATE_TEST_SUITE_P(
    points, nonfinite_critical_points_test_t, ValuesIn(nonfinite_cases), test_name_generator_t<nonfinite_case_t>{});

} // namespace
} // namespace crv::shaping
