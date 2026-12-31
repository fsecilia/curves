// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "refinement_pool_seeder.hpp"
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/segment/amr/interval.hpp>
#include <crv/spline/construction/spline/amr/seed/subdomain_factory.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace crv::spline {
namespace {

struct spline_refinement_pool_seeder_test_t : Test
{
    using x_t = fixed_t<int_t, 8>;
    using scalar_t = float_t;
    using subdomain_t = spline::subdomain_t<scalar_t, x_t>;
    using jet_t = subdomain_t::jet_t;
    using function_sample_t = subdomain_t::function_sample_t;

    struct refinement_pool_t : std::vector<subdomain_t>
    {
        constexpr auto emplace(subdomain_t subdomain) -> void { this->push_back(std::move(subdomain)); }
    };
    struct workspace_t
    {
        refinement_pool_t refinement_pool;
    };
    workspace_t workspace;

    struct common_typestate_t
    {
        workspace_t& workspace;
    };

    struct next_typestate_t : common_typestate_t
    {};

    struct typestate_t : common_typestate_t
    {
        using next_t = next_typestate_t;
    };

    using subdomain_factory_t = seed::subdomain_factory_t<x_t, subdomain_t>;

    struct exception_t
    {
        x_t left_x;
    };

    struct interval_factory_t
    {
        using error_t = spline_construction_error_t<x_t>;

        std::optional<x_t> fail_left_x;
        std::optional<x_t> throw_left_x;

        auto operator()(auto const&, subdomain_t const& subdomain) const -> std::expected<subdomain_t, error_t>
        {
            if (throw_left_x == subdomain.left_x) throw exception_t{subdomain.left_x};
            if (fail_left_x == subdomain.left_x)
            {
                return std::unexpected{error_t{
                    .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
                    .left = subdomain.left_x,
                    .right = subdomain.right_x,
                }};
            }
            return subdomain;
        }
    };

    static constexpr auto max_segment_count = 3;
    static constexpr auto log2_domain_end = 4;
    using sut_t = refinement_pool_seeder_t<typestate_t, subdomain_factory_t, interval_factory_t, max_segment_count,
        log2_domain_end>;
    using critical_points_t = sut_t::critical_points_t;

    sut_t sut{};

    struct target_t
    {
        constexpr auto transfer(jet_t input) const noexcept -> jet_t { return {input.f * 2.0, input.df * 2.0}; }
    };
    static constexpr auto target = target_t{};
};

TEST_F(spline_refinement_pool_seeder_test_t, seeds_one_interval_between_each_exact_supplied_knot)
{
    auto const critical_points = critical_points_t{x_t::literal(101), x_t::literal(102)};

    auto const actual_state = sut(typestate_t{workspace}, target, critical_points);

    ASSERT_TRUE(actual_state);
    ASSERT_EQ(workspace.refinement_pool.size(), 3u);
    EXPECT_EQ(workspace.refinement_pool[0].left_x, x_t{0});
    EXPECT_EQ(workspace.refinement_pool[0].right_x, critical_points[0]);
    EXPECT_EQ(workspace.refinement_pool[1].left_x, critical_points[0]);
    EXPECT_EQ(workspace.refinement_pool[1].right_x, critical_points[1]);
    EXPECT_EQ(workspace.refinement_pool[2].left_x, critical_points[1]);
    EXPECT_EQ(workspace.refinement_pool[2].right_x, sut_t::domain_end);
    EXPECT_EQ(&actual_state->workspace, &workspace);
}

TEST_F(spline_refinement_pool_seeder_test_t, interval_construction_failure_is_propagated_without_continuing)
{
    auto const critical_points = critical_points_t{x_t::literal(101), x_t::literal(102)};
    sut.create_interval.fail_left_x = critical_points[0];

    auto const result = sut(typestate_t{workspace}, target, critical_points);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(),
        (interval_factory_t::error_t{
            .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
            .left = critical_points[0],
            .right = critical_points[1],
        }));
    ASSERT_EQ(workspace.refinement_pool.size(), 1u);
    EXPECT_EQ(workspace.refinement_pool.front().left_x, x_t{0});
    EXPECT_EQ(workspace.refinement_pool.front().right_x, critical_points[0]);
}

TEST_F(spline_refinement_pool_seeder_test_t, interval_exception_is_propagated_without_continuing)
{
    auto const critical_points = critical_points_t{x_t::literal(101), x_t::literal(102)};
    sut.create_interval.throw_left_x = critical_points[0];

    EXPECT_THAT([&] { static_cast<void>(sut(typestate_t{workspace}, target, critical_points)); },
        Throws<exception_t>(Field(&exception_t::left_x, critical_points[0])));
    ASSERT_EQ(workspace.refinement_pool.size(), 1u);
    EXPECT_EQ(workspace.refinement_pool.front().right_x, critical_points[0]);
}

TEST_F(spline_refinement_pool_seeder_test_t, permits_supplied_knots_one_raw_unit_apart)
{
    auto const critical_points = critical_points_t{x_t::literal(100), x_t::literal(101)};

    auto const result = sut(typestate_t{workspace}, target, critical_points);

    ASSERT_TRUE(result);
    ASSERT_EQ(workspace.refinement_pool.size(), 3u);
    EXPECT_EQ(workspace.refinement_pool[1].width(), x_t::literal(1));
}

TEST_F(spline_refinement_pool_seeder_test_t, seeds_whole_domain_without_knots)
{
    ASSERT_TRUE(sut(typestate_t{workspace}, target, {}));
    ASSERT_EQ(workspace.refinement_pool.size(), 1u);
    EXPECT_EQ(workspace.refinement_pool.front().left_x, x_t{0});
    EXPECT_EQ(workspace.refinement_pool.front().right_x, sut_t::domain_end);
}

struct seed_admission_case_t
{
    using x_t = spline_refinement_pool_seeder_test_t::x_t;

    char const* name;
    std::vector<x_t> critical_points;
    spline_construction_error_t<x_t> error;
};

// raw positions in [0, 4096], with a budget of 3 segments
auto seed_admission_cases() -> std::vector<seed_admission_case_t>
{
    using enum spline_construction_error_reason_t;
    using x_t = seed_admission_case_t::x_t;
    auto const at = [](int_t raw) { return x_t::literal(raw); };

    return {
        {"duplicate", {at(101), at(101)}, {invalid_seed_partition, at(101), at(101)}},
        {"reversed", {at(101), at(100)}, {invalid_seed_partition, at(101), at(100)}},
        {"negative", {at(-1)}, {invalid_seed_partition, at(0), at(-1)}},
        {"origin", {at(0)}, {invalid_seed_partition, at(0), at(0)}},
        {"domain_end", {at(4096)}, {invalid_seed_partition, at(0), at(4096)}},
        {"beyond_domain_end", {at(4097)}, {invalid_seed_partition, at(0), at(4097)}},
        {"invalid_after_valid", {at(100), at(4096)}, {invalid_seed_partition, at(100), at(4096)}},
        {"one_interval_over_budget", {at(100), at(101), at(102)}, {segment_budget_exhausted, at(0), at(4096)}},
        {"malformed_before_over_budget", {at(100), at(101), at(102), at(102)},
            {invalid_seed_partition, at(102), at(102)}},
    };
}

struct spline_seed_admission_test_t : spline_refinement_pool_seeder_test_t, WithParamInterface<seed_admission_case_t>
{
    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(jet_t, transfer, (jet_t), (const));
    };
    StrictMock<mock_target_t> mock_target;
};

// the strict target also proves that no sample is taken
TEST_P(spline_seed_admission_test_t, rejects_partition_before_sampling)
{
    auto const result = sut(typestate_t{workspace}, mock_target, GetParam().critical_points);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

TEST_P(spline_seed_admission_test_t, rejected_partition_leaves_pool_empty)
{
    ASSERT_FALSE(sut(typestate_t{workspace}, mock_target, GetParam().critical_points));
    EXPECT_TRUE(workspace.refinement_pool.empty());
}

INSTANTIATE_TEST_SUITE_P(partitions, spline_seed_admission_test_t, ValuesIn(seed_admission_cases()),
    test_name_generator_t<seed_admission_case_t>{});

// the strict mocks prove that neither sampling nor interval construction continues after a rejected sample
struct spline_seed_sample_admission_test_t : spline_refinement_pool_seeder_test_t
{
    using error_t = target::curve_target_error_t<scalar_t>;
    using interval_result_t = std::expected<subdomain_t, interval_factory_t::error_t>;

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(jet_t, transfer, (jet_t), (const));
    };
    StrictMock<mock_target_t> mock_target;

    struct mock_interval_factory_t
    {
        virtual ~mock_interval_factory_t() = default;
        MOCK_METHOD(interval_result_t, call, (subdomain_t const&), (const));
    };
    StrictMock<mock_interval_factory_t> mock_interval_factory;

    struct interval_factory_adapter_t
    {
        using error_t = spline_refinement_pool_seeder_test_t::interval_factory_t::error_t;
        mock_interval_factory_t* mock;
        auto operator()(auto const&, subdomain_t const& subdomain) const -> interval_result_t
        {
            return mock->call(subdomain);
        }
    };

    using sample_sut_t = refinement_pool_seeder_t<typestate_t, subdomain_factory_t, interval_factory_adapter_t,
        max_segment_count, log2_domain_end>;
    sample_sut_t const sample_sut{.create_subdomain = {}, .create_interval = {&mock_interval_factory}};

    static constexpr auto inf = std::numeric_limits<scalar_t>::infinity();

    auto expect_sample(scalar_t x) -> void
    {
        EXPECT_CALL(mock_target, transfer(jet_t{x, 1.0})).WillOnce(Return(jet_t{x, 1.0}));
    }
};

TEST_F(spline_seed_sample_admission_test_t, rejected_origin_stops_seeding)
{
    EXPECT_CALL(mock_target, transfer(jet_t{0.0, 1.0})).WillOnce(Return(jet_t{0.0, inf}));

    EXPECT_THAT([&] { static_cast<void>(sample_sut(typestate_t{workspace}, mock_target, {x_t{4}})); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::tangent_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 0.0}));
    EXPECT_TRUE(workspace.refinement_pool.empty());
}

TEST_F(spline_seed_sample_admission_test_t, rejected_midpoint_stops_seeding_after_first_interval)
{
    InSequence sequence;
    expect_sample(0.0);
    expect_sample(2.0);
    expect_sample(4.0);
    EXPECT_CALL(mock_interval_factory, call(_)).WillOnce(ReturnArg<0>());
    EXPECT_CALL(mock_target, transfer(jet_t{10.0, 1.0})).WillOnce(Return(jet_t{inf, 1.0}));

    EXPECT_THAT([&] { static_cast<void>(sample_sut(typestate_t{workspace}, mock_target, {x_t{4}})); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 10.0}));
    EXPECT_EQ(workspace.refinement_pool.size(), 1u);
}

// each shared knot is sampled once
TEST_F(spline_seed_sample_admission_test_t, reuses_right_sample_as_next_left_sample)
{
    InSequence sequence;
    expect_sample(0.0);
    expect_sample(2.0);
    expect_sample(4.0);
    EXPECT_CALL(mock_interval_factory, call(_)).WillOnce(ReturnArg<0>());
    expect_sample(10.0);
    expect_sample(16.0);
    EXPECT_CALL(mock_interval_factory, call(_)).WillOnce(ReturnArg<0>());

    ASSERT_TRUE(sample_sut(typestate_t{workspace}, mock_target, {x_t{4}}));
    EXPECT_EQ(workspace.refinement_pool[1].left, workspace.refinement_pool[0].right);
}

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

TEST_F(spline_refinement_pool_seeder_test_t, refinement_pool_must_be_empty)
{
    workspace.refinement_pool.push_back({});
    EXPECT_DEBUG_DEATH(static_cast<void>(sut(typestate_t{workspace}, target, {})), "empty");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::spline
