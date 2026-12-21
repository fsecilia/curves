// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "refiner.hpp"
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/segment/amr/approximation_assessor.hpp>
#include <crv/spline/construction/segment/amr/interval.hpp>
#include <crv/spline/construction/segment/amr/subdivision_geometry.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <optional>
#include <queue>
#include <vector>

namespace crv::spline {
namespace {

struct spline_refiner_test_t : Test
{
    using x_t = fixed_t<int_t, 0>;

    struct subdomain_t
    {
        using x_t = spline_refiner_test_t::x_t;

        x_t left_x;
        x_t midpoint_x;
        x_t right_x;

        constexpr auto operator==(subdomain_t const&) const noexcept -> bool = default;
    };

    struct residual_t
    {
        float_t weighted_error;
        constexpr auto operator==(residual_t const&) const noexcept -> bool = default;
    };

    struct approximation_t
    {
        residual_t residual;
        constexpr auto operator==(approximation_t const&) const noexcept -> bool = default;
    };

    struct interval_t
    {
        using subdomain_t = spline_refiner_test_t::subdomain_t;

        int_t id;
        subdomain_t subdomain;
        std::optional<approximation_t> approximation;

        constexpr auto operator==(interval_t const&) const noexcept -> bool = default;
    };

    // gives each interval its own subdomain, so a component that is handed the wrong one is detected
    static constexpr auto subdomain(int_t id) -> subdomain_t
    {
        auto const left = x_t{4 * id};
        return {.left_x = left, .midpoint_x = left + x_t{1}, .right_x = left + x_t{2}};
    }

    static constexpr auto approximated(int_t id) -> interval_t
    {
        auto const [left, midpoint, right] = subdomain(id);
        return approximated(id, left, midpoint, right);
    }

    static constexpr auto approximated(int_t id, x_t left, x_t midpoint, x_t right) -> interval_t
    {
        return {.id = id,
            .subdomain = {left, midpoint, right},
            .approximation = approximation_t{.residual = {static_cast<float_t>(id)}}};
    }

    static constexpr auto required(int_t id) -> interval_t
    {
        auto const [left, midpoint, right] = subdomain(id);
        return required(id, left, midpoint, right);
    }

    static constexpr auto required(int_t id, x_t left, x_t midpoint, x_t right) -> interval_t
    {
        return {.id = id, .subdomain = {left, midpoint, right}, .approximation = std::nullopt};
    }

    struct subdivision_t
    {
        interval_t left;
        interval_t right;
    };

    using error_t = spline_construction_error_t<x_t>;
    using subdivision_result_t = std::expected<subdivision_t, error_t>;

    using intervals_t = std::vector<interval_t>;

    struct workspace_t
    {
        std::priority_queue<interval_t, std::vector<interval_t>, interval_priority_less_t> refinement_pool;
        intervals_t completed_intervals;
    };
    workspace_t workspace;

    struct next_typestate_t
    {
        workspace_t& workspace;
    };

    struct typestate_t
    {
        workspace_t& workspace;
        using next_t = next_typestate_t;
    };

    struct sample_target_function_t
    {};
    sample_target_function_t sample_target_function{};

    using assessment_t = approximation_assessment_t<float_t>;

    struct mock_approximation_assessor_t
    {
        virtual ~mock_approximation_assessor_t() = default;
        MOCK_METHOD(assessment_t, call, (residual_t const&), (const, noexcept));
    };
    StrictMock<mock_approximation_assessor_t> mock_assess_approximation;

    struct approximation_assessor_t
    {
        mock_approximation_assessor_t* mock = nullptr;
        auto operator()(residual_t const& residual) const noexcept -> assessment_t { return mock->call(residual); }
    };

    struct mock_subdivision_geometry_classifier_t
    {
        virtual ~mock_subdivision_geometry_classifier_t() = default;
        MOCK_METHOD(subdivision_geometry_t, call, (subdomain_t const&), (const, noexcept));
    };
    StrictMock<mock_subdivision_geometry_classifier_t> mock_classify_geometry;

    struct subdivision_geometry_classifier_t
    {
        mock_subdivision_geometry_classifier_t* mock = nullptr;
        auto operator()(subdomain_t const& subdomain) const noexcept -> subdivision_geometry_t
        {
            return mock->call(subdomain);
        }
    };

    auto expect_quality(interval_t const& interval, approximation_quality_t quality) -> void
    {
        EXPECT_CALL(mock_assess_approximation, call(interval.approximation->residual))
            .WillOnce(Return(assessment_t{.quality = quality, .effective_tolerance = 0.0}));
    }

    auto expect_geometry(interval_t const& interval, subdivision_geometry_t geometry) -> void
    {
        EXPECT_CALL(mock_classify_geometry, call(interval.subdomain)).WillOnce(Return(geometry));
    }

    // completes the interval on quality alone
    auto expect_accepted(interval_t const& interval) -> void
    {
        expect_quality(interval, approximation_quality_t::meets_requested_tolerance);
    }

    // makes the interval eligible for optional refinement
    auto expect_optional(interval_t const& interval) -> void
    {
        expect_quality(interval, approximation_quality_t::exceeds_effective_tolerance);
        expect_geometry(interval, subdivision_geometry_t::children_meet_min_width);
    }

    struct mock_subdivider_t
    {
        virtual ~mock_subdivider_t() = default;
        MOCK_METHOD(
            subdivision_result_t, call, (sample_target_function_t const&, interval_t const&), (const, noexcept));
    };
    StrictMock<mock_subdivider_t> mock_subdivide;

    struct subdivider_t
    {
        using interval_t = spline_refiner_test_t::interval_t;
        using error_t = spline_refiner_test_t::error_t;
        mock_subdivider_t* mock = nullptr;

        auto operator()(auto const& sample_target_function, interval_t const& interval) const noexcept
            -> subdivision_result_t
        {
            return mock->call(sample_target_function, interval);
        }
    };

    static constexpr int_t max_segment_count = 4;
    using sut_t = refiner_t<typestate_t, subdivider_t, approximation_assessor_t, subdivision_geometry_classifier_t,
        max_segment_count>;

    sut_t sut{.assess_approximation = approximation_assessor_t{&mock_assess_approximation},
        .classify_geometry = subdivision_geometry_classifier_t{&mock_classify_geometry},
        .subdivide = subdivider_t{&mock_subdivide}};
};

TEST_F(spline_refiner_test_t, acceptable_complete_interval_finishes)
{
    workspace.refinement_pool.push(approximated(1));
    expect_accepted(approximated(1));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_TRUE(result);
    EXPECT_EQ(&result->workspace, &workspace);
    EXPECT_TRUE(workspace.refinement_pool.empty());
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{approximated(1)}));
}

TEST_F(spline_refiner_test_t, acceptable_full_pool_can_complete)
{
    for (auto id = int_t{1}; id <= max_segment_count; ++id) workspace.refinement_pool.push(approximated(id));
    for (auto id = max_segment_count; id >= 1; --id) expect_accepted(approximated(id));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_TRUE(workspace.refinement_pool.empty());
    EXPECT_EQ(workspace.completed_intervals,
        (intervals_t{approximated(4), approximated(3), approximated(2), approximated(1)}));
}

// The strict assessor mock rejects any assessment of the parent, which has no residual to assess.
TEST_F(spline_refiner_test_t, required_interval_forces_subdivision_without_quality_evaluation)
{
    workspace.refinement_pool.push(required(10));

    expect_geometry(required(10), subdivision_geometry_t::children_meet_min_width);
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), required(10)))
        .WillOnce(Return(subdivision_t{approximated(20), approximated(30)}));
    expect_accepted(approximated(30));
    expect_accepted(approximated(20));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{approximated(30), approximated(20)}));
}

TEST_F(spline_refiner_test_t, construction_failure_is_propagated_without_replacing_parent)
{
    auto const parent = required(10, x_t{4}, x_t{5}, x_t{6});
    auto const failure = error_t{
        .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{4},
        .right = x_t{5},
    };
    workspace.refinement_pool.push(parent);
    expect_geometry(parent, subdivision_geometry_t::children_meet_min_width);
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), parent)).WillOnce(Return(std::unexpected{failure}));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), failure);
    ASSERT_EQ(workspace.refinement_pool.size(), 1u);
    EXPECT_EQ(workspace.refinement_pool.top(), parent);
    EXPECT_TRUE(workspace.completed_intervals.empty());
}

// an interval factory that rejects a residual throws through the subdivider
struct spline_refiner_exception_test_t : spline_refiner_test_t
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{107};

    struct mock_throwing_subdivider_t
    {
        virtual ~mock_throwing_subdivider_t() = default;
        MOCK_METHOD(subdivision_result_t, call, (sample_target_function_t const&, interval_t const&), (const));
    };
    StrictMock<mock_throwing_subdivider_t> mock_throwing_subdivide;

    struct throwing_subdivider_t
    {
        using interval_t = spline_refiner_test_t::interval_t;
        using error_t = spline_refiner_test_t::error_t;
        mock_throwing_subdivider_t* mock = nullptr;

        auto operator()(auto const& sample_target_function, interval_t const& interval) const -> subdivision_result_t
        {
            return mock->call(sample_target_function, interval);
        }
    };

    using throwing_sut_t = refiner_t<typestate_t, throwing_subdivider_t, approximation_assessor_t,
        subdivision_geometry_classifier_t, max_segment_count>;
    throwing_sut_t throwing_sut{.assess_approximation = approximation_assessor_t{&mock_assess_approximation},
        .classify_geometry = subdivision_geometry_classifier_t{&mock_classify_geometry},
        .subdivide = throwing_subdivider_t{&mock_throwing_subdivide}};
};

TEST_F(spline_refiner_exception_test_t, subdivision_exception_leaves_parent_in_pool)
{
    auto const parent = approximated(10, x_t{4}, x_t{5}, x_t{6});
    workspace.refinement_pool.push(parent);
    {
        InSequence sequence;
        expect_optional(parent);
        EXPECT_CALL(mock_throwing_subdivide, call(Ref(sample_target_function), parent)).WillOnce(Throw(failure));
    }

    EXPECT_THAT([&] { static_cast<void>(throwing_sut(typestate_t{workspace}, sample_target_function)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
    ASSERT_EQ(workspace.refinement_pool.size(), 1u);
    EXPECT_EQ(workspace.refinement_pool.top(), parent);
    EXPECT_TRUE(workspace.completed_intervals.empty());
}

// The pool and the completed intervals share one budget. Once it is full, the intervals that remain are still assessed
// one at a time.
TEST_F(spline_refiner_test_t, optional_refinement_stops_at_combined_segment_budget)
{
    workspace.refinement_pool.push(approximated(10));
    workspace.refinement_pool.push(approximated(20));

    InSequence sequence;
    expect_optional(approximated(20));
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), approximated(20)))
        .WillOnce(Return(subdivision_t{approximated(40), approximated(30)}));
    expect_accepted(approximated(40));
    expect_optional(approximated(30));
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), approximated(30)))
        .WillOnce(Return(subdivision_t{approximated(50), approximated(60)}));
    expect_optional(approximated(60));
    expect_accepted(approximated(50));
    expect_optional(approximated(10));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_TRUE(workspace.refinement_pool.empty());
    EXPECT_EQ(workspace.completed_intervals,
        (intervals_t{approximated(40), approximated(60), approximated(50), approximated(10)}));
}

TEST_F(spline_refiner_test_t, required_refinement_uses_last_split_before_optional_work)
{
    auto const mandatory = required(5, x_t{8}, x_t{9}, x_t{10});
    auto const optional = approximated(90);
    auto const complete = approximated(1);
    workspace.refinement_pool.push(mandatory);
    workspace.refinement_pool.push(optional);
    workspace.refinement_pool.push(complete);

    InSequence sequence;
    expect_geometry(mandatory, subdivision_geometry_t::children_meet_min_width);
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), mandatory))
        .WillOnce(Return(subdivision_t{approximated(2), approximated(3)}));
    expect_optional(optional);
    expect_accepted(approximated(3));
    expect_accepted(approximated(2));
    expect_accepted(complete);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_TRUE(result);
    EXPECT_TRUE(workspace.refinement_pool.empty());
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{optional, approximated(3), approximated(2), complete}));
}

TEST_F(spline_refiner_test_t, required_refinement_fails_at_segment_budget_with_exact_range)
{
    workspace.refinement_pool.push(approximated(1));
    workspace.refinement_pool.push(approximated(2));
    workspace.refinement_pool.push(approximated(3));
    auto const mandatory = required(4, x_t{11}, x_t{12}, x_t{15});
    workspace.refinement_pool.push(mandatory);
    expect_geometry(mandatory, subdivision_geometry_t::children_meet_min_width);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().reason, spline_construction_error_reason_t::segment_budget_exhausted);
    EXPECT_EQ(result.error().left, x_t{11});
    EXPECT_EQ(result.error().right, x_t{15});
}

TEST_F(spline_refiner_test_t, required_refinement_fails_when_no_distinct_midpoint_exists)
{
    auto const mandatory = required(1, x_t{7}, x_t{7}, x_t{8});
    workspace.refinement_pool.push(mandatory);
    expect_geometry(mandatory, subdivision_geometry_t::no_interior_midpoint);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().reason, spline_construction_error_reason_t::minimum_interval_width);
    EXPECT_EQ(result.error().left, x_t{7});
    EXPECT_EQ(result.error().right, x_t{8});
}

// at a full budget, an unapproximated interval that also can't be bisected reports the geometric limit
TEST_F(spline_refiner_test_t, required_refinement_reports_missing_midpoint_before_full_budget)
{
    for (auto id = int_t{1}; id < max_segment_count; ++id) workspace.refinement_pool.push(approximated(id));
    auto const mandatory = required(9, x_t{7}, x_t{7}, x_t{8});
    workspace.refinement_pool.push(mandatory);
    expect_geometry(mandatory, subdivision_geometry_t::no_interior_midpoint);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{
            .reason = spline_construction_error_reason_t::minimum_interval_width, .left = x_t{7}, .right = x_t{8}}));
}

TEST_F(spline_refiner_test_t, required_refinement_ignores_min_width)
{
    workspace.refinement_pool.push(required(10));

    InSequence sequence;
    expect_geometry(required(10), subdivision_geometry_t::children_below_min_width);
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), required(10)))
        .WillOnce(Return(subdivision_t{approximated(20), approximated(30)}));
    expect_accepted(approximated(30));
    expect_accepted(approximated(20));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{approximated(30), approximated(20)}));
}

// A child without an approximation is as mandatory as its parent. It stays ahead of its approximated sibling, and
// fails with its own range rather than completing.
TEST_F(spline_refiner_test_t, required_child_without_midpoint_fails_before_sibling_is_assessed)
{
    auto const parent = required(10, x_t{4}, x_t{5}, x_t{7});
    auto const child = required(20, x_t{4}, x_t{4}, x_t{5});
    workspace.refinement_pool.push(parent);

    InSequence sequence;
    expect_geometry(parent, subdivision_geometry_t::children_below_min_width);
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), parent))
        .WillOnce(Return(subdivision_t{child, approximated(30)}));
    expect_geometry(child, subdivision_geometry_t::no_interior_midpoint);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{
            .reason = spline_construction_error_reason_t::minimum_interval_width, .left = x_t{4}, .right = x_t{5}}));
}

// optional refinement that spends the last segment on a child without an approximation can't fall back to its parent
TEST_F(spline_refiner_test_t, optional_split_with_required_child_fails_at_segment_budget)
{
    workspace.refinement_pool.push(approximated(1));
    workspace.refinement_pool.push(approximated(2));
    workspace.refinement_pool.push(approximated(50));

    InSequence sequence;
    expect_optional(approximated(50));
    EXPECT_CALL(mock_subdivide, call(Ref(sample_target_function), approximated(50)))
        .WillOnce(Return(subdivision_t{approximated(3), required(60)}));
    expect_geometry(required(60), subdivision_geometry_t::children_meet_min_width);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (error_t{.reason = spline_construction_error_reason_t::segment_budget_exhausted,
            .left = required(60).subdomain.left_x,
            .right = required(60).subdomain.right_x}));
}

// an interval that can't be split completes above tolerance, and the rest of a full pool is still assessed
TEST_F(spline_refiner_test_t, geometric_limit_at_full_budget_does_not_stop_assessment)
{
    for (auto id = int_t{1}; id <= max_segment_count; ++id) workspace.refinement_pool.push(approximated(id));

    InSequence sequence;
    expect_quality(approximated(4), approximation_quality_t::exceeds_effective_tolerance);
    expect_geometry(approximated(4), subdivision_geometry_t::children_below_min_width);
    for (auto id = max_segment_count - 1; id >= 1; --id) expect_accepted(approximated(id));

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_EQ(workspace.completed_intervals,
        (intervals_t{approximated(4), approximated(3), approximated(2), approximated(1)}));
}

//
// completion without a split
//

// Strict mocks verify that an accepted approximation never reaches the classifier, and that none of these split.
struct accepted_quality_case_t
{
    char const* name;
    approximation_quality_t quality;
};

struct spline_refiner_accepted_quality_test_t : spline_refiner_test_t, WithParamInterface<accepted_quality_case_t>
{};

TEST_P(spline_refiner_accepted_quality_test_t, completes_without_consulting_geometry)
{
    workspace.refinement_pool.push(approximated(1));
    expect_quality(approximated(1), GetParam().quality);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{approximated(1)}));
}

accepted_quality_case_t const accepted_quality_cases[] = {
    {"meets_requested_tolerance", approximation_quality_t::meets_requested_tolerance},
    {"meets_effective_tolerance", approximation_quality_t::meets_effective_tolerance},
};
INSTANTIATE_TEST_SUITE_P(cases, spline_refiner_accepted_quality_test_t, ValuesIn(accepted_quality_cases),
    test_name_generator_t<accepted_quality_case_t>{});

struct limiting_geometry_case_t
{
    char const* name;
    subdivision_geometry_t geometry;
};

struct spline_refiner_limiting_geometry_test_t : spline_refiner_test_t, WithParamInterface<limiting_geometry_case_t>
{};

TEST_P(spline_refiner_limiting_geometry_test_t, completes_above_tolerance)
{
    workspace.refinement_pool.push(approximated(1));
    expect_quality(approximated(1), approximation_quality_t::exceeds_effective_tolerance);
    expect_geometry(approximated(1), GetParam().geometry);

    auto const result = sut(typestate_t{workspace}, sample_target_function);

    EXPECT_TRUE(result);
    EXPECT_EQ(workspace.completed_intervals, (intervals_t{approximated(1)}));
}

limiting_geometry_case_t const limiting_geometry_cases[] = {
    {"no_interior_midpoint", subdivision_geometry_t::no_interior_midpoint},
    {"children_below_min_width", subdivision_geometry_t::children_below_min_width},
};
INSTANTIATE_TEST_SUITE_P(cases, spline_refiner_limiting_geometry_test_t, ValuesIn(limiting_geometry_cases),
    test_name_generator_t<limiting_geometry_case_t>{});

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

TEST_F(spline_refiner_test_t, asserts_on_empty_refinement_pool)
{
    EXPECT_DEBUG_DEATH(static_cast<void>(sut(typestate_t{workspace}, sample_target_function)), "must not be empty");
}

TEST_F(spline_refiner_test_t, asserts_on_overfull_refinement_pool)
{
    for (auto id = int_t{1}; id <= max_segment_count + 1; ++id) workspace.refinement_pool.push(approximated(id));
    EXPECT_DEBUG_DEATH(static_cast<void>(sut(typestate_t{workspace}, sample_target_function)), "overfull");
}

TEST_F(spline_refiner_test_t, asserts_on_non_empty_completed_intervals)
{
    workspace.refinement_pool.push(approximated(1));
    workspace.completed_intervals.push_back(approximated(2));
    EXPECT_DEBUG_DEATH(static_cast<void>(sut(typestate_t{workspace}, sample_target_function)), "must be empty");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::spline
