// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "spline_generator.hpp"
#include <crv/math/fixed/fixed.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <vector>

namespace crv::spline {
namespace {

struct spline_generator_test_t : Test
{
    struct target_t
    {
        constexpr auto transfer(float_t x) const noexcept -> float_t { return x; }
    };
    static constexpr auto target = target_t{};
    using scalar_t = float_t;

    using x_t = fixed_t<int_t, 0>;
    using error_t = spline_construction_error_t<x_t>;

    using critical_points_t = std::vector<x_t>;

    struct spline_t
    {
        int_t id = 7;
    };

    using refinement_pool_t = int_t;

    struct scratch_t
    {
        int_t pending = 0;
        int_t completed = 0;
    };
    scratch_t scratch;

    struct workspace_t
    {
        auto empty() const noexcept -> bool { return scratch->pending == 0 && scratch->completed == 0; }
        auto clear() noexcept -> void { *scratch = {}; }
        scratch_t* scratch;
    };

    struct initial_state_t
    {
        workspace_t& ws;
    };

    struct unrefined_state_t
    {
        workspace_t& workspace;
        int_t id = 0;
    };

    struct report_t
    {
        int_t id = 0;

        auto operator==(report_t const&) const noexcept -> bool = default;
    };

    struct unassembled_state_t
    {
        using report_t = spline_generator_test_t::report_t;

        workspace_t& workspace;
        int_t id = 0;
    };

    struct typestates_t
    {
        using workspace_t = workspace_t;
        using initial_t = initial_state_t;
        using unassembled_t = unassembled_state_t;
    };

    using seeding_result_t = std::expected<unrefined_state_t, error_t>;
    using refinement_result_t = std::expected<unassembled_state_t, error_t>;
    using assembly_result_t = std::expected<report_t, error_t>;

    struct mock_refinement_seeder_t
    {
        virtual ~mock_refinement_seeder_t() = default;
        MOCK_METHOD(seeding_result_t, call, (initial_state_t, target_t const&, critical_points_t));
    };
    StrictMock<mock_refinement_seeder_t> mock_seeder;

    struct refinement_seeder_t
    {
        using critical_points_t = spline_generator_test_t::critical_points_t;
        using error_t = spline_generator_test_t::error_t;
        mock_refinement_seeder_t* mock;

        auto operator()(initial_state_t state, auto const& passed_target, critical_points_t const& critical_points)
            -> seeding_result_t
        {
            return mock->call(state, passed_target, critical_points);
        }
    };

    struct mock_refiner_t
    {
        virtual ~mock_refiner_t() = default;
        MOCK_METHOD(refinement_result_t, call, (unrefined_state_t, target_t const&));
    };
    StrictMock<mock_refiner_t> mock_refiner;

    struct refiner_t
    {
        using error_t = spline_generator_test_t::error_t;
        using result_t = spline_generator_test_t::refinement_result_t;

        mock_refiner_t* mock;
        auto operator()(unrefined_state_t state, auto const& passed_target) { return mock->call(state, passed_target); }
    };

    struct mock_assembler_t
    {
        virtual ~mock_assembler_t() = default;
        MOCK_METHOD(assembly_result_t, call, (unassembled_state_t, spline_t&));
    };
    StrictMock<mock_assembler_t> mock_assembler;

    struct assembler_t
    {
        using error_t = spline_generator_test_t::error_t;
        using result_t = spline_generator_test_t::assembly_result_t;

        mock_assembler_t* mock = nullptr;
        auto operator()(unassembled_state_t state, spline_t& spline) -> result_t { return mock->call(state, spline); }
    };

    using generator_t = spline_generator_t<scalar_t, x_t, spline_t, typestates_t, refinement_pool_t,
        refinement_seeder_t, refiner_t, assembler_t>;

    generator_t generator{
        refinement_seeder_t{&mock_seeder},
        refiner_t{&mock_refiner},
        assembler_t{&mock_assembler},
        workspace_t{&scratch},
    };

    spline_t spline;

    static auto successful_seed(initial_state_t state) -> seeding_result_t
    {
        return unrefined_state_t{.workspace = state.ws, .id = 100};
    }

    static auto successful_refinement(unrefined_state_t state) -> refinement_result_t
    {
        return unassembled_state_t{.workspace = state.workspace, .id = 200};
    }
};

TEST_F(spline_generator_test_t, forwards_states_and_target)
{
    InSequence seq;
    void const* expected_target_address = nullptr;
    workspace_t* expected_workspace_address = nullptr;

    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([&](initial_state_t state, auto const& passed_target, auto) {
        expected_target_address = &passed_target;
        expected_workspace_address = &state.ws;
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([&](unrefined_state_t state, auto const& passed_target) {
        EXPECT_EQ(static_cast<void const*>(&passed_target), expected_target_address);
        EXPECT_EQ(&state.workspace, expected_workspace_address);
        EXPECT_EQ(state.id, 100);
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, _)).WillOnce([&](unassembled_state_t state, spline_t&) -> assembly_result_t {
        EXPECT_EQ(&state.workspace, expected_workspace_address);
        EXPECT_EQ(state.id, 200);
        return {};
    });

    EXPECT_TRUE(generator(spline, target, {}));
}

TEST_F(spline_generator_test_t, preserves_exact_critical_points_while_sorting_and_deduplicating)
{
    auto const critical_points = critical_points_t{x_t{11}, x_t{5}, x_t{7}, x_t{5}};
    auto const expected = critical_points_t{x_t{5}, x_t{7}, x_t{11}};

    EXPECT_CALL(mock_seeder, call(_, _, expected)).WillOnce([](initial_state_t state, auto const&, auto) {
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([](unrefined_state_t state, auto const&) {
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, _)).WillOnce(Return(assembly_result_t{}));

    EXPECT_TRUE(generator(spline, target, critical_points));
}

TEST_F(spline_generator_test_t, passes_workspace_reference_to_initial_state_and_assembler)
{
    workspace_t* workspace_address = nullptr;
    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([&](initial_state_t state, auto const&, auto) {
        EXPECT_TRUE(state.ws.empty());
        workspace_address = &state.ws;
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([](unrefined_state_t state, auto const&) {
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, _)).WillOnce([&](unassembled_state_t state, spline_t&) -> assembly_result_t {
        EXPECT_EQ(&state.workspace, workspace_address);
        return {};
    });

    EXPECT_TRUE(generator(spline, target, {}));
}

TEST_F(spline_generator_test_t, passes_spline_reference_to_assembler)
{
    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([](initial_state_t state, auto const&, auto) {
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([](unrefined_state_t state, auto const&) {
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, Ref(spline))).WillOnce(Return(assembly_result_t{}));

    EXPECT_TRUE(generator(spline, target, {}));
}

TEST_F(spline_generator_test_t, returns_report_from_assembler)
{
    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([](initial_state_t state, auto const&, auto) {
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([](unrefined_state_t state, auto const&) {
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, _)).WillOnce(Return(report_t{.id = 41}));

    EXPECT_EQ(generator(spline, target, {}), (generator_t::result_t{report_t{.id = 41}}));
}

TEST_F(spline_generator_test_t, clears_dirty_initial_workspace_before_seeding)
{
    scratch = {.pending = 2, .completed = 3};
    InSequence seq;
    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([](initial_state_t state, auto const&, auto) {
        EXPECT_TRUE(state.ws.empty());
        return successful_seed(state);
    });
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([](unrefined_state_t state, auto const&) {
        return successful_refinement(state);
    });
    EXPECT_CALL(mock_assembler, call(_, Ref(spline))).WillOnce(Return(assembly_result_t{}));

    EXPECT_TRUE(generator(spline, target, {}));
}

struct spline_generator_retry_test_t : spline_generator_test_t
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure_exception{19};
    int_t const initial_id = 17;
    int_t const retry_id = 23;

    auto expect_seed() -> void
    {
        EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([this](initial_state_t state, auto const&, auto) {
            EXPECT_TRUE(state.ws.empty());
            scratch.pending = 2;
            return successful_seed(state);
        });
    }

    auto expect_refinement() -> void
    {
        EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([this](unrefined_state_t state, auto const&) {
            scratch = {.completed = 2};
            return successful_refinement(state);
        });
    }

    // expects a complete request with clean entry and a newly published destination
    auto expect_success(int_t id) -> void
    {
        InSequence seq;
        expect_seed();
        expect_refinement();
        EXPECT_CALL(mock_assembler, call(_, Ref(spline))).WillOnce([id](unassembled_state_t state, spline_t& dest) {
            dest.id = id;
            state.workspace.clear();
            return assembly_result_t{};
        });
    }

    auto SetUp() -> void override
    {
        expect_success(initial_id);
        ASSERT_TRUE(generator(spline, target, {}));
        ASSERT_EQ(spline.id, initial_id);
    }

    auto expect_retry() -> void
    {
        EXPECT_EQ(spline.id, initial_id);
        expect_success(retry_id);
        ASSERT_TRUE(generator(spline, target, {}));
        EXPECT_EQ(spline.id, retry_id);
    }

    auto expect_exception() -> void
    {
        EXPECT_THAT([this] { static_cast<void>(generator(spline, target, {})); },
            Throws<exception_t>(Field(&exception_t::code, failure_exception.code)));
    }
};

TEST_F(spline_generator_retry_test_t, reuses_workspace_after_success)
{
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, preserves_seeding_error_and_retries)
{
    auto const failure = error_t{
        .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{3},
        .right = x_t{4},
    };
    EXPECT_CALL(mock_seeder, call(_, _, _)).WillOnce([&](initial_state_t state, auto const&, auto) -> seeding_result_t {
        EXPECT_TRUE(state.ws.empty());
        scratch.pending = 1;
        return std::unexpected{failure};
    });

    auto const result = generator(spline, target, {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), failure);
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, preserves_refinement_error_and_retries)
{
    auto const failure = error_t{
        .reason = spline_construction_error_reason_t::segment_budget_exhausted,
        .left = x_t{1},
        .right = x_t{2},
    };
    InSequence seq;
    expect_seed();
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([&](unrefined_state_t, auto const&) -> refinement_result_t {
        scratch = {.pending = 1, .completed = 1};
        return std::unexpected{failure};
    });

    auto const result = generator(spline, target, {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), failure);
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, preserves_assembly_error_and_retries)
{
    auto const failure = error_t{
        .reason = spline_construction_error_reason_t::tangent_not_representable,
        .left = x_t{5},
        .right = x_t{6},
    };
    InSequence seq;
    expect_seed();
    expect_refinement();
    EXPECT_CALL(mock_assembler, call(_, Ref(spline))).WillOnce(Return(std::unexpected{failure}));

    auto const result = generator(spline, target, {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), failure);
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, propagates_exception_before_scratch_mutation_and_retries)
{
    EXPECT_CALL(mock_seeder, call(_, _, _))
        .WillOnce([this](initial_state_t state, auto const&, auto) -> seeding_result_t {
            EXPECT_TRUE(state.ws.empty());
            throw failure_exception;
        });

    expect_exception();
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, propagates_exception_after_partial_seeding_and_retries)
{
    EXPECT_CALL(mock_seeder, call(_, _, _))
        .WillOnce([this](initial_state_t state, auto const&, auto) -> seeding_result_t {
            EXPECT_TRUE(state.ws.empty());
            scratch.pending = 1;
            throw failure_exception;
        });

    expect_exception();
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, propagates_exception_after_partial_refinement_and_retries)
{
    InSequence seq;
    expect_seed();
    EXPECT_CALL(mock_refiner, call(_, _)).WillOnce([this](unrefined_state_t, auto const&) -> refinement_result_t {
        scratch = {.pending = 1, .completed = 1};
        throw failure_exception;
    });

    expect_exception();
    expect_retry();
}

TEST_F(spline_generator_retry_test_t, propagates_exception_during_assembly_preparation_and_retries)
{
    InSequence seq;
    expect_seed();
    expect_refinement();
    EXPECT_CALL(mock_assembler, call(_, Ref(spline))).WillOnce(Throw(failure_exception));

    expect_exception();
    expect_retry();
}

struct spline_generator_factory_test_t : Test
{
    struct approximation_assessor_t
    {
        float_t requested_tolerance;
    };

    struct subdivision_geometry_classifier_t
    {};

    struct tangent_validator_t
    {};

    struct segment_locator_validator_t
    {
        int_t marker = 13;
    };

    struct tangent_extender_t
    {
        float_t y_limit;
        int_t extract_float;
        tangent_validator_t validate;
    };

    struct bounds_shifter_t
    {
        int_t marker = 17;
    };

    struct bounds_propagator_t
    {
        bounds_shifter_t shifter{.marker = -1};
    };

    struct segment_validator_t
    {
        bounds_propagator_t propagate;
    };

    struct segment_factory_t
    {
        struct quantizer_t
        {
            int_t shifter;
        };

        struct segment_quantizer_t
        {
            int_t extract_float;

            struct searcher_t
            {
                quantizer_t quantize;

                struct builder_t
                {
                    quantizer_t quantize;
                    segment_validator_t validate;
                };
                builder_t build;
            };
            searcher_t search;
        };
        segment_quantizer_t quantize_segment;

        struct segment_packer_t
        {
            int_t pack_field;
        };
        segment_packer_t pack_segment;
    };

    struct interval_factory_t
    {
        segment_factory_t segment_factory;
        int_t calc_right_gain_slope;
        segment_validator_t validate_segment{.propagate = {.shifter = {.marker = -1}}};
        int_t accept_final_endpoint;
        int_t approximant_factory;
        int_t convert_hermite;
        int_t convert_local_coordinate;
        int_t estimate_residual;
    };

    struct refinement_pool_seeder_t
    {
        int_t create_subdomain;
        interval_factory_t create_interval;
    };

    struct subdivider_t
    {
        int_t bisect;
        interval_factory_t create_interval;
    };

    struct refiner_t
    {
        approximation_assessor_t assess_approximation;
        subdivision_geometry_classifier_t classify_geometry;
        subdivider_t subdivide;
    };

    struct assembler_t
    {
        int_t sort_intervals;
        int_t project_segments;
        int_t prepare_locator_keys;
        segment_locator_validator_t validate_segment_locator;
        tangent_extender_t extend_tangent;
    };

    struct spline_generator_t
    {
        refinement_pool_seeder_t seeder;
        refiner_t refiner;
        assembler_t assembler;
    };

    struct policy_t
    {
        using scalar_t = float_t;
        using refinement_pool_seeder_t = spline_generator_factory_test_t::refinement_pool_seeder_t;
        using interval_factory_t = spline_generator_factory_test_t::interval_factory_t;
        using segment_factory_t = spline_generator_factory_test_t::segment_factory_t;
        using segment_validator_t = spline_generator_factory_test_t::segment_validator_t;
        using bounds_shifter_t = spline_generator_factory_test_t::bounds_shifter_t;
        using approximation_assessor_t = spline_generator_factory_test_t::approximation_assessor_t;
        using refiner_t = spline_generator_factory_test_t::refiner_t;
        using tangent_validator_t = spline_generator_factory_test_t::tangent_validator_t;
        using segment_locator_validator_t = spline_generator_factory_test_t::segment_locator_validator_t;
        using tangent_extender_t = spline_generator_factory_test_t::tangent_extender_t;
        using assembler_t = spline_generator_factory_test_t::assembler_t;
        using spline_generator_t = spline_generator_factory_test_t::spline_generator_t;

        static constexpr auto y_limit = 1000.0;
    };
};

TEST_F(spline_generator_factory_test_t, wires_runtime_and_policy_constants)
{
    auto const generator = spline_generator_factory_t<policy_t>{}(1.5);

    EXPECT_EQ(generator.refiner.assess_approximation.requested_tolerance, 1.5);
    EXPECT_EQ(generator.assembler.extend_tangent.y_limit, policy_t::y_limit);
    EXPECT_EQ(generator.assembler.validate_segment_locator.marker, 13);
}

TEST_F(spline_generator_factory_test_t, wires_segment_validator_into_seed_intervals)
{
    auto const generator = spline_generator_factory_t<policy_t>{}(1.5);

    EXPECT_EQ(generator.seeder.create_interval.validate_segment.propagate.shifter.marker, 17);
    EXPECT_EQ(generator.seeder.create_interval.segment_factory.quantize_segment.search.build.validate.propagate.shifter
                  .marker,
        17);
}

TEST_F(spline_generator_factory_test_t, wires_segment_validator_into_subdivided_intervals)
{
    auto const generator = spline_generator_factory_t<policy_t>{}(1.5);

    EXPECT_EQ(generator.refiner.subdivide.create_interval.validate_segment.propagate.shifter.marker, 17);
    EXPECT_EQ(generator.refiner.subdivide.create_interval.segment_factory.quantize_segment.search.build.validate
                  .propagate.shifter.marker,
        17);
}

} // namespace
} // namespace crv::spline
