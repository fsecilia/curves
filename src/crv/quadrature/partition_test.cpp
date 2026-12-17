// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "partition.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <concepts>
#include <forward_list>
#include <gmock/gmock.h>
#include <limits>
#include <list>
#include <stdexcept>
#include <string>
#include <vector>

namespace crv::quadrature {
namespace {

using scalar_t = float_t;

static_assert(critical_point_range<std::array<scalar_t, 0>, scalar_t>);
static_assert(critical_point_range<std::vector<scalar_t>, scalar_t>);
static_assert(critical_point_range<std::list<scalar_t>, scalar_t>);
static_assert(critical_point_range<std::vector<int_t>, scalar_t>);

// seeding walks backward
static_assert(!critical_point_range<std::forward_list<scalar_t>, scalar_t>);
static_assert(!critical_point_range<std::vector<std::string>, scalar_t>);
static_assert(!critical_point_range<scalar_t, scalar_t>);

static_assert(std::derived_from<partition_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(partition_error_reason_t::domain_end_not_finite) == "domain_end_not_finite");
static_assert(error_name(partition_error_reason_t::domain_end_not_positive) == "domain_end_not_positive");
static_assert(error_name(partition_error_reason_t::critical_point_not_finite) == "critical_point_not_finite");
static_assert(error_name(partition_error_reason_t::critical_point_outside_domain) == "critical_point_outside_domain");
static_assert(error_name(partition_error_reason_t::critical_points_not_increasing) == "critical_points_not_increasing");

struct partition_message_case_t
{
    partition_error_reason_t reason;
    char const* message;
};

struct partition_message_test_t : TestWithParam<partition_message_case_t>
{};

TEST_P(partition_message_test_t, describes_rejected_value)
{
    auto const error = partition_error_t<scalar_t>{.reason = GetParam().reason, .index = 3, .coordinate = 2.5};
    EXPECT_EQ(diagnostic_message(error), GetParam().message);
}

// a domain end has no index, so its message omits one
partition_message_case_t const partition_message_cases[] = {
    {partition_error_reason_t::domain_end_not_finite,
        "quadrature partition rejected: domain_end_not_finite; domain end 2.5"},
    {partition_error_reason_t::domain_end_not_positive,
        "quadrature partition rejected: domain_end_not_positive; domain end 2.5"},
    {partition_error_reason_t::critical_point_not_finite,
        "quadrature partition rejected: critical_point_not_finite; critical point 2.5 at index 3"},
    {partition_error_reason_t::critical_point_outside_domain,
        "quadrature partition rejected: critical_point_outside_domain; critical point 2.5 at index 3"},
    {partition_error_reason_t::critical_points_not_increasing,
        "quadrature partition rejected: critical_points_not_increasing; critical point 2.5 at index 3"},
};
INSTANTIATE_TEST_SUITE_P(reasons, partition_message_test_t, ValuesIn(partition_message_cases));

using limits_t = std::numeric_limits<scalar_t>;

static_assert((require_domain_end(limits_t::denorm_min()), true));
static_assert((require_domain_end(limits_t::max()), true));

struct invalid_domain_end_case_t
{
    char const* name;
    scalar_t domain_end;
    partition_error_reason_t reason;
};

struct require_domain_end_test_t : TestWithParam<invalid_domain_end_case_t>
{
    using error_t = partition_error_t<scalar_t>;
};

TEST_P(require_domain_end_test_t, reports_reason_and_coordinate)
{
    EXPECT_THAT([] { require_domain_end(GetParam().domain_end); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, GetParam().reason), Field(&error_t::index, 0),
            Field(&error_t::coordinate, NanSensitiveDoubleEq(GetParam().domain_end)))));
}

invalid_domain_end_case_t const invalid_domain_end_cases[] = {
    {"nan", limits_t::quiet_NaN(), partition_error_reason_t::domain_end_not_finite},
    {"positive_infinity", limits_t::infinity(), partition_error_reason_t::domain_end_not_finite},
    {"negative_infinity", -limits_t::infinity(), partition_error_reason_t::domain_end_not_finite},
    {"zero", 0.0, partition_error_reason_t::domain_end_not_positive},
    {"negative", -limits_t::denorm_min(), partition_error_reason_t::domain_end_not_positive},
};
INSTANTIATE_TEST_SUITE_P(domain_ends, require_domain_end_test_t, ValuesIn(invalid_domain_end_cases),
    test_name_generator_t<invalid_domain_end_case_t>{});

} // namespace
} // namespace crv::quadrature
