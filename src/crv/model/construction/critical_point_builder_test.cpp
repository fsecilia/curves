// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "critical_point_builder.hpp"
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <exception>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>

namespace crv::model::construction {
namespace {

using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
using scalar_t = spline_policy_t::scalar_t;
using x_t = spline_policy_t::x_t;

// separates every distinct pair, so these tests see only what the builder does on its own
struct distinct_rule_t
{
    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return left < right; }
};

struct critical_point_sequence_test_t : Test
{
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(std::vector<scalar_t>, critical_points, (), (const));
    };
    StrictMock<mock_curve_t> mock_curve;
    critical_point_builder_t<scalar_t, x_t, distinct_rule_t> const sut{};
    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
};

TEST_F(critical_point_sequence_test_t, curve_without_points_has_empty_partitions)
{
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(std::vector<scalar_t>{}));

    auto const points = sut(mock_curve, domain_end);

    EXPECT_TRUE(points.integration.empty());
    EXPECT_TRUE(points.spline.empty());
}

// none of these is on the fixed grid
TEST_F(critical_point_sequence_test_t, sorts_scalars_exactly_and_rounds_only_spline_points)
{
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(std::vector<scalar_t>{0.3, 0.1, 0.2}));

    auto const points = sut(mock_curve, domain_end);

    EXPECT_EQ(points.integration, (std::vector<scalar_t>{0.1, 0.2, 0.3}));
    EXPECT_EQ(points.spline, (std::vector<x_t>{to_fixed<x_t>(0.1), to_fixed<x_t>(0.2), to_fixed<x_t>(0.3)}));
}

TEST_F(critical_point_sequence_test_t, omits_points_outside_open_domain)
{
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(std::vector<scalar_t>{300, domain_end, 2, 1, 0, -1}));

    auto const points = sut(mock_curve, domain_end);

    EXPECT_EQ(points.integration, (std::vector<scalar_t>{1, 2}));
    EXPECT_EQ(points.spline, (std::vector<x_t>{x_t{1}, x_t{2}}));
}

struct invalid_point_case_t
{
    std::vector<scalar_t> points;
    shaping::critical_point_error_t error;
};

invalid_point_case_t const invalid_point_cases[] = {
    {{std::numeric_limits<scalar_t>::quiet_NaN()},
        {shaping::critical_point_error_reason_t::nan, shaping::critical_point_origin_t::curve, 0}},
    {{std::numeric_limits<scalar_t>::infinity()},
        {shaping::critical_point_error_reason_t::positive_infinity, shaping::critical_point_origin_t::curve, 0}},
    {{-std::numeric_limits<scalar_t>::infinity()},
        {shaping::critical_point_error_reason_t::negative_infinity, shaping::critical_point_origin_t::curve, 0}},
    {{7, -1, std::numeric_limits<scalar_t>::quiet_NaN(), std::numeric_limits<scalar_t>::infinity(), 3},
        {shaping::critical_point_error_reason_t::nan, shaping::critical_point_origin_t::curve, 2}},
};

struct invalid_critical_point_test_t : critical_point_sequence_test_t, WithParamInterface<invalid_point_case_t>
{};

TEST_P(invalid_critical_point_test_t, rejects_nonfinite_coordinate_before_filtering)
{
    auto const& test_case = GetParam();
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(test_case.points));

    try
    {
        static_cast<void>(sut(mock_curve, domain_end));
        FAIL() << "Expected a critical point admission error";
    }
    catch (shaping::critical_point_exception_t const& exception)
    {
        EXPECT_EQ(exception.diagnostic(), test_case.error);
    }
}

INSTANTIATE_TEST_SUITE_P(points, invalid_critical_point_test_t, ValuesIn(invalid_point_cases));

TEST_F(critical_point_sequence_test_t, preserves_scalar_partition_and_independent_fixed_geometry)
{
    auto const quantum = std::ldexp(scalar_t{1}, -static_cast<int>(x_t::frac_bits));
    auto const near_zero = quantum / 4;
    // The production domain is too large to represent a scalar just below its fixed endpoint.
    auto const small_domain_end = scalar_t{1} / 8;
    auto const near_end = small_domain_end - quantum / 4;
    auto const interior = small_domain_end / 2;
    auto const near_interior = interior + quantum / 4;
    EXPECT_CALL(mock_curve, critical_points)
        .WillOnce(Return(
            std::vector<scalar_t>{small_domain_end, -1, near_interior, near_zero, interior, near_end, interior, 0, 1}));

    auto const points = sut(mock_curve, small_domain_end);

    EXPECT_EQ(points.integration, (std::vector<scalar_t>{near_zero, interior, near_interior, near_end}));
    EXPECT_EQ(points.spline, (std::vector<x_t>{to_fixed<x_t>(interior)}));
}

// The rule decides which points partition the integration domain. The strict mock also proves which neighbors the
// builder asks about.
struct critical_point_admission_test_t : critical_point_sequence_test_t
{
    static constexpr auto first = scalar_t{2};
    static constexpr auto second = scalar_t{3};
    static constexpr auto third = scalar_t{5};

    struct mock_rule_t
    {
        virtual ~mock_rule_t() = default;
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
    };
    StrictMock<mock_rule_t> mock_rule;

    struct rule_t
    {
        mock_rule_t* mock = nullptr;
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
    };

    using sut_t = critical_point_builder_t<scalar_t, x_t, rule_t>;
    sut_t const sut{.rule = rule_t{&mock_rule}};

    auto expect_points(std::vector<scalar_t> points) -> void
    {
        EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(std::move(points)));
    }

    auto expect_resolved(scalar_t left, scalar_t right, bool resolved) -> void
    {
        EXPECT_CALL(mock_rule, resolves(left, right)).WillOnce(Return(resolved));
    }

    // expects a point to be resolved from the previous admitted point and from the domain end
    auto expect_admitted(scalar_t previous, scalar_t point) -> void
    {
        expect_resolved(previous, point, true);
        expect_resolved(point, domain_end, true);
    }

    static auto fixed(std::vector<scalar_t> const& points) -> std::vector<x_t>
    {
        auto result = std::vector<x_t>{};
        for (auto const point : points) result.push_back(to_fixed<x_t>(point));
        return result;
    }
};

TEST_F(critical_point_admission_test_t, curve_without_points_asks_nothing)
{
    expect_points({});
    EXPECT_TRUE(sut(mock_curve, domain_end).integration.empty());
}

TEST_F(critical_point_admission_test_t, admits_point_resolved_from_both_domain_bounds)
{
    expect_points({first});
    expect_admitted(0, first);
    EXPECT_EQ(sut(mock_curve, domain_end).integration, (std::vector<scalar_t>{first}));
}

TEST_F(critical_point_admission_test_t, omits_point_unresolved_from_origin)
{
    expect_points({first});
    expect_resolved(0, first, false);
    EXPECT_TRUE(sut(mock_curve, domain_end).integration.empty());
}

TEST_F(critical_point_admission_test_t, omits_point_unresolved_from_domain_end)
{
    expect_points({first});
    expect_resolved(0, first, true);
    expect_resolved(first, domain_end, false);
    EXPECT_TRUE(sut(mock_curve, domain_end).integration.empty());
}

TEST_F(critical_point_admission_test_t, keeps_earlier_of_two_unresolved_points)
{
    expect_points({second, first});
    expect_admitted(0, first);
    expect_resolved(first, second, false);
    EXPECT_EQ(sut(mock_curve, domain_end).integration, (std::vector<scalar_t>{first}));
}

// every point of a cluster is compared with the one that was kept
TEST_F(critical_point_admission_test_t, keeps_earliest_of_unresolved_cluster)
{
    expect_points({third, first, second});
    expect_admitted(0, first);
    expect_resolved(first, second, false);
    expect_resolved(first, third, false);
    EXPECT_EQ(sut(mock_curve, domain_end).integration, (std::vector<scalar_t>{first}));
}

TEST_F(critical_point_admission_test_t, omits_whole_cluster_unresolved_from_domain_end)
{
    expect_points({first, second, third});
    for (auto const point : {first, second, third})
    {
        expect_resolved(0, point, true);
        expect_resolved(point, domain_end, false);
    }
    EXPECT_TRUE(sut(mock_curve, domain_end).integration.empty());
}

// the omitted point is never the left neighbor, so a chain is not merged as a whole
TEST_F(critical_point_admission_test_t, compares_with_last_admitted_point)
{
    expect_points({first, second, third});
    expect_admitted(0, first);
    expect_resolved(first, second, false);
    expect_admitted(first, third);
    EXPECT_EQ(sut(mock_curve, domain_end).integration, (std::vector<scalar_t>{first, third}));
}

TEST_F(critical_point_admission_test_t, spline_keeps_points_omitted_from_integration)
{
    expect_points({first, second, third});
    expect_admitted(0, first);
    expect_resolved(first, second, false);
    expect_resolved(first, third, true);
    expect_resolved(third, domain_end, false);
    EXPECT_EQ(sut(mock_curve, domain_end).spline, fixed({first, second, third}));
}

struct invalid_domain_end_case_t
{
    char const* name;
    scalar_t domain_end;
    domain_end_error_reason_t reason;
};

constexpr auto scalar_limits = std::numeric_limits<scalar_t>{};
auto const x_quantum = from_fixed<scalar_t>(x_t::literal(1));
auto const x_limit
    = std::ldexp(scalar_t{1}, std::numeric_limits<x_t::value_t>::digits - static_cast<int>(x_t::frac_bits));

invalid_domain_end_case_t const invalid_domain_end_cases[] = {
    {"nan", scalar_limits.quiet_NaN(), domain_end_error_reason_t::not_finite},
    {"positive_infinity", scalar_limits.infinity(), domain_end_error_reason_t::not_finite},
    {"negative_infinity", -scalar_limits.infinity(), domain_end_error_reason_t::not_finite},
    {"zero", 0.0, domain_end_error_reason_t::not_positive},
    {"negative_zero", -0.0, domain_end_error_reason_t::not_positive},
    {"smallest_negative", -scalar_limits.denorm_min(), domain_end_error_reason_t::not_positive},
    {"negative", -256.0, domain_end_error_reason_t::not_positive},
    {"first_above_fixed_range", x_limit, domain_end_error_reason_t::not_representable},
    {"largest_scalar", scalar_limits.max(), domain_end_error_reason_t::not_representable},
    {"smallest_positive", scalar_limits.denorm_min(), domain_end_error_reason_t::rounds_to_zero},
    {"tie_rounding_to_zero", x_quantum / 2, domain_end_error_reason_t::rounds_to_zero},
};

struct invalid_domain_end_test_t : critical_point_sequence_test_t, WithParamInterface<invalid_domain_end_case_t>
{};

// the strict curve also proves that points are not requested
TEST_P(invalid_domain_end_test_t, rejects_domain_end_before_enumerating_points)
{
    EXPECT_THAT([this] { static_cast<void>(sut(mock_curve, GetParam().domain_end)); },
        throws_diagnostic<domain_end_error_t<scalar_t>>(
            Field(&domain_end_error_t<scalar_t>::reason, GetParam().reason)));
}

INSTANTIATE_TEST_SUITE_P(domain_ends, invalid_domain_end_test_t, ValuesIn(invalid_domain_end_cases),
    test_name_generator_t<invalid_domain_end_case_t>{});

TEST_F(critical_point_sequence_test_t, domain_end_error_preserves_rejected_value)
{
    EXPECT_THAT([this] { static_cast<void>(sut(mock_curve, -3.5)); },
        throws_diagnostic<domain_end_error_t<scalar_t>>(Field(&domain_end_error_t<scalar_t>::domain_end, -3.5)));
}

TEST_F(critical_point_sequence_test_t, domain_end_error_describes_itself_through_standard_base)
{
    EXPECT_THAT([this] { static_cast<void>(sut(mock_curve, -3.5)); },
        ThrowsMessage<std::exception>("domain end -3.5 rejected: not_positive"));
}

static_assert(std::derived_from<domain_end_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(domain_end_error_reason_t::not_finite) == "not_finite");
static_assert(error_name(domain_end_error_reason_t::not_positive) == "not_positive");
static_assert(error_name(domain_end_error_reason_t::not_representable) == "not_representable");
static_assert(error_name(domain_end_error_reason_t::rounds_to_zero) == "rounds_to_zero");

struct valid_domain_end_case_t
{
    char const* name;
    scalar_t domain_end;
    std::vector<scalar_t> points;
    std::vector<scalar_t> integration;
    std::vector<x_t> spline;
};

// 1/8 is on the fixed grid, and scalars near it resolve 1/4 of a fixed quantum
auto valid_domain_end_cases() -> std::vector<valid_domain_end_case_t>
{
    auto const on_grid = scalar_t{1} / 8;
    auto const quarter = x_quantum / 4;
    auto const largest = std::nextafter(x_limit, scalar_t{0});
    auto const fixed = [](scalar_t value) { return to_fixed<x_t>(value); };

    return {
        {"one_quantum", x_quantum, {quarter, x_quantum}, {quarter}, {}},
        {"rounds_up_to_one_quantum", 3 * quarter, {quarter}, {quarter}, {}},
        {"largest_representable", largest, {1, largest}, {1}, {fixed(1)}},
        {"off_grid_rounds_down", on_grid + quarter, {on_grid, on_grid + quarter}, {on_grid}, {}},
        {"off_grid_rounds_up", on_grid + 3 * quarter, {on_grid, on_grid + quarter}, {on_grid, on_grid + quarter},
            {fixed(on_grid)}},
    };
}

struct valid_domain_end_test_t : critical_point_sequence_test_t, WithParamInterface<valid_domain_end_case_t>
{};

TEST_P(valid_domain_end_test_t, bounds_scalar_and_fixed_partitions_independently)
{
    auto const& test_case = GetParam();
    EXPECT_CALL(mock_curve, critical_points).WillOnce(Return(test_case.points));

    auto const points = sut(mock_curve, test_case.domain_end);

    EXPECT_EQ(points.integration, test_case.integration);
    EXPECT_EQ(points.spline, test_case.spline);
}

INSTANTIATE_TEST_SUITE_P(domain_ends, valid_domain_end_test_t, ValuesIn(valid_domain_end_cases()),
    test_name_generator_t<valid_domain_end_case_t>{});

} // namespace
} // namespace crv::model::construction
