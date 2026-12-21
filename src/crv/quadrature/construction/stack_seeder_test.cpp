// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "stack_seeder.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <exception>
#include <gmock/gmock.h>
#include <initializer_list>
#include <limits>
#include <optional>
#include <vector>

namespace crv::quadrature::construction {
namespace {

using scalar_t = float_t;
using segment_t = construction::sampled_segment_t<scalar_t>;
using refinement_t = construction::sampled_refinement_t<scalar_t>;
using stack_t = std::vector<segment_t>;

// ====================================================================================================================
// stack_seeder_t
// ====================================================================================================================

// The fixture values make stack_seeder_t's arithmetic exactly representable, so segment_t::operator==() can compare
// the floating fields directly.

struct quadrature_stack_seeder_test_t : Test
{
    stack_t stack{};

    static auto create_segment(scalar_t left, scalar_t right, scalar_t tolerance) noexcept -> segment_t
    {
        return segment_t{
            .left = left,
            .right = right,
            .coarse_integral = left + right,
            .tolerance = tolerance,
            .depth = 0,
        };
    }

    struct integral_t
    {
        using estimate_t = scalar_t;
        auto estimate(scalar_t, scalar_t) const noexcept -> estimate_t;
        auto integrate(scalar_t left, scalar_t right) const -> sampled_area_t<scalar_t> { return {left + right, {}}; }

        // classifies every segment as assessable; the mock below covers rejection
        auto resolves(scalar_t, scalar_t) const noexcept -> bool { return true; }
    };
    integral_t integral;

    static constexpr auto domain_end = 1024.0;
    static constexpr auto global_tolerance = 1.0;

    using sut_t = stack_seeder_t<scalar_t>;
    sut_t sut{};
};

// --------------------------------------------------------------------------------------------------------------------
// no critical points
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_test_no_critical_points_t : quadrature_stack_seeder_test_t
{
    quadrature_stack_seeder_test_no_critical_points_t()
    {
        sut.seed(stack, integral, domain_end, global_tolerance, std::initializer_list<scalar_t>{});
    }
};

TEST_F(quadrature_stack_seeder_test_no_critical_points_t, segment)
{
    EXPECT_EQ(stack.back(), create_segment(0.0, domain_end, global_tolerance));
}

// --------------------------------------------------------------------------------------------------------------------
// one critical point
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_test_one_critical_point_t : quadrature_stack_seeder_test_t
{
    quadrature_stack_seeder_test_one_critical_point_t()
    {
        sut.seed(stack, integral, domain_end, global_tolerance, std::initializer_list<scalar_t>{domain_end / 3.0});
    }
};

TEST_F(quadrature_stack_seeder_test_one_critical_point_t, segments)
{
    EXPECT_EQ(stack.back(), create_segment(0.0, domain_end / 3.0, global_tolerance / 3.0));
    stack.pop_back();
    EXPECT_EQ(stack.back(),
        create_segment(domain_end / 3.0, domain_end, global_tolerance * (domain_end - domain_end / 3.0) / domain_end));
}

// --------------------------------------------------------------------------------------------------------------------
// many critical points
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_test_many_critical_points_t : quadrature_stack_seeder_test_t
{
    quadrature_stack_seeder_test_many_critical_points_t()
    {
        sut.seed(stack, integral, domain_end, global_tolerance,
            std::initializer_list{domain_end / 5.0, domain_end / 3.0, domain_end / 2.0});
    }
};

TEST_F(quadrature_stack_seeder_test_many_critical_points_t, segments)
{
    EXPECT_EQ(stack.back(), create_segment(0.0, domain_end / 5.0, global_tolerance / 5.0));
    stack.pop_back();

    EXPECT_EQ(stack.back(),
        create_segment(
            domain_end / 5.0, domain_end / 3.0, global_tolerance * (domain_end / 3.0 - domain_end / 5.0) / domain_end));
    stack.pop_back();

    EXPECT_EQ(stack.back(),
        create_segment(
            domain_end / 3.0, domain_end / 2.0, global_tolerance * (domain_end / 2.0 - domain_end / 3.0) / domain_end));
    stack.pop_back();

    EXPECT_EQ(stack.back(), create_segment(domain_end / 2.0, domain_end, global_tolerance / 2.0));
}

// --------------------------------------------------------------------------------------------------------------------
// partition admission
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_admission_test_t : quadrature_stack_seeder_test_t
{
    using error_t = partition_error_t<scalar_t>;

    struct mock_integral_t
    {
        virtual ~mock_integral_t() = default;
        MOCK_METHOD(sampled_area_t<scalar_t>, integrate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
    };
    StrictMock<mock_integral_t> mock_integral;

    struct integral_t
    {
        using estimate_t = scalar_t;
        mock_integral_t* mock;
        auto estimate(scalar_t, scalar_t) const -> estimate_t;
        auto integrate(scalar_t left, scalar_t right) const -> sampled_area_t<scalar_t>
        {
            return mock->integrate(left, right);
        }
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
    };
    integral_t integral{&mock_integral};

    // returns the admission error, if any
    auto seed(scalar_t end, auto const& critical_points) -> std::optional<error_t>
    {
        try
        {
            sut.seed(stack, integral, end, global_tolerance, critical_points);
        }
        catch (partition_exception_t<scalar_t> const& exception)
        {
            return exception.diagnostic();
        }
        return std::nullopt;
    }
};

struct invalid_partition_case_t
{
    char const* name;
    scalar_t domain_end;
    std::vector<scalar_t> critical_points;
    partition_error_reason_t reason;
    std::size_t index;
};

constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
constexpr auto inf_value = std::numeric_limits<scalar_t>::infinity();
constexpr auto min_value = std::numeric_limits<scalar_t>::denorm_min();

invalid_partition_case_t const invalid_partition_cases[] = {
    {"nan_end", nan_value, {}, partition_error_reason_t::domain_end_not_finite, 0},
    {"positive_infinite_end", inf_value, {}, partition_error_reason_t::domain_end_not_finite, 0},
    {"negative_infinite_end", -inf_value, {}, partition_error_reason_t::domain_end_not_finite, 0},
    {"zero_end", 0.0, {}, partition_error_reason_t::domain_end_not_positive, 0},
    {"negative_end", -min_value, {}, partition_error_reason_t::domain_end_not_positive, 0},
    {"invalid_end_before_invalid_point", -1.0, {nan_value}, partition_error_reason_t::domain_end_not_positive, 0},
    {"nan_point", 8.0, {nan_value}, partition_error_reason_t::critical_point_not_finite, 0},
    {"positive_infinite_point", 8.0, {inf_value}, partition_error_reason_t::critical_point_not_finite, 0},
    {"negative_infinite_point", 8.0, {-inf_value}, partition_error_reason_t::critical_point_not_finite, 0},
    {"negative_point", 8.0, {-min_value}, partition_error_reason_t::critical_point_outside_domain, 0},
    {"point_at_origin", 8.0, {0.0}, partition_error_reason_t::critical_point_outside_domain, 0},
    {"point_at_end", 8.0, {8.0}, partition_error_reason_t::critical_point_outside_domain, 0},
    {"point_beyond_end", 8.0, {9.0}, partition_error_reason_t::critical_point_outside_domain, 0},
    {"duplicate", 8.0, {2.0, 2.0}, partition_error_reason_t::critical_points_not_increasing, 1},
    {"reversed", 8.0, {4.0, 2.0}, partition_error_reason_t::critical_points_not_increasing, 1},
    {"nan_before_valid", 8.0, {nan_value, 4.0}, partition_error_reason_t::critical_point_not_finite, 0},
    {"nan_after_valid", 8.0, {2.0, 4.0, nan_value}, partition_error_reason_t::critical_point_not_finite, 2},
    {"outside_after_valid", 8.0, {2.0, 4.0, 8.0}, partition_error_reason_t::critical_point_outside_domain, 2},
};

struct quadrature_stack_seeder_invalid_partition_test_t : quadrature_stack_seeder_admission_test_t,
                                                          WithParamInterface<invalid_partition_case_t>
{};

// the strict integral also proves that no geometry is classified and no rule runs
TEST_P(quadrature_stack_seeder_invalid_partition_test_t, reports_reason_before_integrating)
{
    auto const error = seed(GetParam().domain_end, GetParam().critical_points);

    ASSERT_TRUE(error);
    EXPECT_EQ(error->reason, GetParam().reason);
}

TEST_P(quadrature_stack_seeder_invalid_partition_test_t, reports_index)
{
    auto const error = seed(GetParam().domain_end, GetParam().critical_points);

    ASSERT_TRUE(error);
    EXPECT_EQ(error->index, GetParam().index);
}

TEST_P(quadrature_stack_seeder_invalid_partition_test_t, leaves_stack_empty)
{
    ASSERT_TRUE(seed(GetParam().domain_end, GetParam().critical_points));
    EXPECT_TRUE(stack.empty());
}

INSTANTIATE_TEST_SUITE_P(partitions, quadrature_stack_seeder_invalid_partition_test_t,
    ValuesIn(invalid_partition_cases), test_name_generator_t<invalid_partition_case_t>{});

TEST_F(quadrature_stack_seeder_admission_test_t, rejection_describes_itself_through_standard_base)
{
    auto const critical_points = std::vector<scalar_t>{2.0, 9.5};
    EXPECT_THAT([&] { sut.seed(stack, integral, scalar_t{8}, global_tolerance, critical_points); },
        ThrowsMessage<std::exception>(
            "quadrature partition rejected: critical_point_outside_domain; critical point 9.5 at index 1"));
}

TEST_F(quadrature_stack_seeder_admission_test_t, reports_rejected_domain_end)
{
    EXPECT_EQ(seed(-3.5, std::vector<scalar_t>{}),
        (error_t{.reason = partition_error_reason_t::domain_end_not_positive, .index = 0, .coordinate = -3.5}));
}

TEST_F(quadrature_stack_seeder_admission_test_t, reports_rejected_coordinate)
{
    EXPECT_EQ(seed(8.0, std::vector<scalar_t>{2.0, 9.5}),
        (error_t{.reason = partition_error_reason_t::critical_point_outside_domain, .index = 1, .coordinate = 9.5}));
}

// 2^53 and 2^53 + 1 are distinct integers but the same 53-bit scalar
TEST_F(quadrature_stack_seeder_admission_test_t, rejects_points_that_coalesce_during_conversion)
{
    constexpr auto first = int64_t{1} << 53;
    EXPECT_EQ(seed(std::ldexp(1.0, 60), std::array{first, first + 1}),
        (error_t{.reason = partition_error_reason_t::critical_points_not_increasing,
            .index = 1,
            .coordinate = static_cast<scalar_t>(first)}));
}

// each segment is classified immediately before its own coarse integral
TEST_F(quadrature_stack_seeder_admission_test_t, retains_samples_with_each_seed)
{
    using sample_t = construction::sample_t<scalar_t>;
    EXPECT_CALL(mock_integral, resolves(3.0, 5.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(3.0, 5.0))
        .WillOnce(Return(sampled_area_t<scalar_t>{7.0, {sample_t{4.0, 3.5}}}));
    EXPECT_CALL(mock_integral, resolves(0.0, 3.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(0.0, 3.0))
        .WillOnce(Return(sampled_area_t<scalar_t>{6.0, {sample_t{1.5, 2.0}}}));

    ASSERT_FALSE(seed(5.0, std::array{3.0}));
    ASSERT_EQ(stack.size(), 2);
    EXPECT_THAT(stack.back().samples, ElementsAre(sample_t{1.5, 2.0}));
    EXPECT_THAT(stack.front().samples, ElementsAre(sample_t{4.0, 3.5}));
}

TEST_F(quadrature_stack_seeder_admission_test_t, assesses_and_integrates_admitted_partition_from_right_to_left)
{
    auto const sequence = InSequence{};
    EXPECT_CALL(mock_integral, resolves(4.0, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(4.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, resolves(2.0, 4.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(2.0, 4.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, resolves(0.0, 2.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(0.0, 2.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));

    EXPECT_FALSE(seed(8.0, std::array{2.0, 4.0}));
}

TEST_F(quadrature_stack_seeder_admission_test_t, tolerance_share_may_round_to_zero)
{
    EXPECT_CALL(mock_integral, resolves(_, _)).WillRepeatedly(Return(true));
    EXPECT_CALL(mock_integral, integrate(_, _)).WillRepeatedly(Return(sampled_area_t<scalar_t>{1.0, {}}));
    sut.seed(stack, integral, 8.0, min_value, std::array{2.0});

    EXPECT_EQ(stack.back().tolerance, 0.0);
}

// --------------------------------------------------------------------------------------------------------------------
// seed assessment
//
// A valid partition can contain a segment that refinement cannot assess. It is rejected before its integrand is
// sampled, and the segments seeded before it stay on the stack.
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_assessment_test_t : quadrature_stack_seeder_admission_test_t
{
    using error_t = adaptive_error_t<scalar_t>;

    static auto fails_with(adaptive_error_reason_t reason, scalar_t left, scalar_t right)
    {
        return throws_diagnostic<error_t>(error_t{.reason = reason, .left = left, .right = right});
    }
};

// the smallest domain has no interior midpoint; the strict integral proves that nothing is classified or sampled
TEST_F(quadrature_stack_seeder_assessment_test_t, admits_smallest_positive_domain_but_cannot_assess_it)
{
    EXPECT_THAT([&] { sut.seed(stack, integral, min_value, global_tolerance, std::array<scalar_t, 0>{}); },
        fails_with(adaptive_error_reason_t::no_interior_midpoint, 0.0, min_value));
}

TEST_F(quadrature_stack_seeder_assessment_test_t, admits_adjacent_points_but_rejects_their_segment_before_sampling)
{
    auto const left = 3.0;
    auto const right = std::nextafter(left, 4.0);
    auto const sequence = InSequence{};
    EXPECT_CALL(mock_integral, resolves(right, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(right, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));

    EXPECT_THAT([&] { sut.seed(stack, integral, 8.0, global_tolerance, std::array{left, right}); },
        fails_with(adaptive_error_reason_t::no_interior_midpoint, left, right));
}

TEST_F(quadrature_stack_seeder_assessment_test_t, rejects_unresolved_segment_before_sampling)
{
    auto const sequence = InSequence{};
    EXPECT_CALL(mock_integral, resolves(4.0, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(4.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, resolves(2.0, 4.0)).WillOnce(Return(false));

    EXPECT_THAT([&] { sut.seed(stack, integral, 8.0, global_tolerance, std::array{2.0, 4.0}); },
        fails_with(adaptive_error_reason_t::unresolved_parent_geometry, 2.0, 4.0));
}

TEST_F(quadrature_stack_seeder_assessment_test_t, keeps_segments_seeded_before_rejection)
{
    EXPECT_CALL(mock_integral, resolves(4.0, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(4.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, resolves(2.0, 4.0)).WillOnce(Return(false));
    EXPECT_ANY_THROW(sut.seed(stack, integral, 8.0, global_tolerance, std::array{2.0, 4.0}));

    EXPECT_THAT(stack, ElementsAre(Field(&segment_t::left, 4.0)));
}

// seeding runs right to left, so the rightmost unassessable segment is reported
TEST_F(quadrature_stack_seeder_assessment_test_t, reports_rightmost_unassessable_segment)
{
    EXPECT_CALL(mock_integral, resolves(4.0, 8.0)).WillOnce(Return(false));

    EXPECT_THAT([&] { sut.seed(stack, integral, 8.0, global_tolerance, std::array{2.0, 4.0}); },
        fails_with(adaptive_error_reason_t::unresolved_parent_geometry, 4.0, 8.0));
}

// --------------------------------------------------------------------------------------------------------------------
// coarse areas
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_stack_seeder_invalid_area_test_t : quadrature_stack_seeder_admission_test_t,
                                                     WithParamInterface<scalar_t>
{
    using error_t = adaptive_error_t<scalar_t>;

    static auto failure(scalar_t left, scalar_t right) -> error_t
    {
        return {.reason = adaptive_error_reason_t::coarse_area_not_finite, .left = left, .right = right};
    }

    auto seed_partition() -> void { sut.seed(stack, integral, 8.0, global_tolerance, std::array{2.0, 4.0}); }
};

TEST_P(quadrature_stack_seeder_invalid_area_test_t, rejects_first_seed_without_integrating_more)
{
    EXPECT_CALL(mock_integral, resolves(4.0, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(4.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{GetParam(), {}}));

    EXPECT_THAT([&] { seed_partition(); }, throws_diagnostic<error_t>(failure(4.0, 8.0)));
    EXPECT_TRUE(stack.empty());
}

TEST_P(quadrature_stack_seeder_invalid_area_test_t, rejects_last_seed)
{
    EXPECT_CALL(mock_integral, resolves(_, _)).WillRepeatedly(Return(true));
    auto const sequence = InSequence{};
    EXPECT_CALL(mock_integral, integrate(4.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, integrate(2.0, 4.0)).WillOnce(Return(sampled_area_t<scalar_t>{1.0, {}}));
    EXPECT_CALL(mock_integral, integrate(0.0, 2.0)).WillOnce(Return(sampled_area_t<scalar_t>{GetParam(), {}}));

    EXPECT_THAT([&] { seed_partition(); }, throws_diagnostic<error_t>(failure(0.0, 2.0)));
}

INSTANTIATE_TEST_SUITE_P(areas, quadrature_stack_seeder_invalid_area_test_t, Values(nan_value, inf_value, -inf_value));

struct quadrature_stack_seeder_valid_area_test_t : quadrature_stack_seeder_admission_test_t,
                                                   WithParamInterface<scalar_t>
{};

TEST_P(quadrature_stack_seeder_valid_area_test_t, keeps_area_unchanged)
{
    EXPECT_CALL(mock_integral, resolves(0.0, 8.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, integrate(0.0, 8.0)).WillOnce(Return(sampled_area_t<scalar_t>{GetParam(), {}}));
    sut.seed(stack, integral, 8.0, global_tolerance, std::array<scalar_t, 0>{});

    EXPECT_EQ(stack.back().coarse_integral, GetParam());
}

INSTANTIATE_TEST_SUITE_P(areas, quadrature_stack_seeder_valid_area_test_t,
    Values(0.0, -1.0, std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::lowest()));

// --------------------------------------------------------------------------------------------------------------------
// death tests
// --------------------------------------------------------------------------------------------------------------------

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

struct quadrature_stack_seeder_death_tests_t : quadrature_stack_seeder_test_t
{};

TEST_F(quadrature_stack_seeder_death_tests_t, asserts_on_non_empty_stack)
{
    stack.push_back(create_segment(0.0, 1.0, 0.1));

    EXPECT_DEBUG_DEATH(
        sut.seed(stack, integral, domain_end, global_tolerance, std::initializer_list{0.0}), "empty before seeding");
}

#endif

} // namespace
} // namespace crv::quadrature::construction
