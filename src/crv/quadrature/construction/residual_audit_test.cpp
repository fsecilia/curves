// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "residual_audit.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <stdexcept>

namespace crv::quadrature::construction {
namespace {

struct residual_audit_test_t : Test
{
    using scalar_t = float_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;

    struct integral_t
    {
        int_t value;
        auto operator==(integral_t const&) const noexcept -> bool = default;
    };
    integral_t const integral{17};

    struct audited_model_t
    {
        int_t model;
        samples_t<scalar_t> samples;
        auto operator==(audited_model_t const&) const noexcept -> bool = default;
    };

    using parent_result_t = std::expected<audited_model_t, parent_audit_error_t>;
    using gap_result_t = std::expected<void, gap_audit_error_t>;

    struct mock_parent_audit_t
    {
        MOCK_METHOD(parent_result_t, call,
            (integral_t const&, segment_t const&, refinement_t const&, scalar_t, origin_allowance_t<scalar_t> const&),
            (const));
    };
    StrictMock<mock_parent_audit_t> mock_parent_audit;

    struct parent_audit_t
    {
        mock_parent_audit_t* mock;
        auto operator()(integral_t const& integral, segment_t const& parent, refinement_t const& refinement,
            scalar_t tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> parent_result_t
        {
            return mock->call(integral, parent, refinement, tolerance, origin_allowance);
        }
    };

    struct mock_gap_audit_t
    {
        MOCK_METHOD(gap_result_t, call,
            (integral_t const&, segment_t const&, refinement_t const&, audited_model_t, scalar_t,
                origin_allowance_t<scalar_t> const&),
            (const));
    };
    StrictMock<mock_gap_audit_t> mock_gap_audit;

    struct gap_audit_t
    {
        mock_gap_audit_t* mock;
        auto operator()(integral_t const& integral, segment_t const& parent, refinement_t const& refinement,
            audited_model_t model, scalar_t tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const
            -> gap_result_t
        {
            return mock->call(integral, parent, refinement, std::move(model), tolerance, origin_allowance);
        }
    };

    residual_audit_t<scalar_t, parent_audit_t, gap_audit_t> sut{
        .audit_parent = {&mock_parent_audit}, .audit_gaps = {&mock_gap_audit}};

    segment_t const parent{
        .left = 2.0, .right = 6.0, .coarse_integral = 16.0, .tolerance = 1.0, .depth = 0, .samples = {{4.0, 4.0}}};
    refinement_t const refinement{
        .left
        = {.left = 2.0, .right = 4.0, .coarse_integral = 6.0, .tolerance = 0.5, .depth = 1, .samples = {{3.0, 3.0}}},
        .right
        = {.left = 4.0, .right = 6.0, .coarse_integral = 10.0, .tolerance = 0.5, .depth = 1, .samples = {{5.0, 5.0}}},
        .refined_integral = 16.0,
        .refined_error = 0.0,
        .children_resolved = true,
    };
    audited_model_t const audited{23, {{2.0, 2.0}, {4.0, 4.0}, {6.0, 6.0}}};
    static constexpr auto mean_tolerance = 0.25;
    static constexpr auto origin_allowance = origin_allowance_t<scalar_t>{.first_query = 0.125};

    auto expect_parent() -> void
    {
        EXPECT_CALL(mock_parent_audit, call(integral, parent, refinement, mean_tolerance, origin_allowance))
            .WillOnce(Return(audited));
    }

    auto run() const -> bool { return sut(integral, parent, refinement, mean_tolerance, origin_allowance); }

    auto error(adaptive_error_reason_t reason) const -> adaptive_error_t<scalar_t>
    {
        return {.reason = reason, .left = parent.left, .right = parent.right};
    }
};

TEST_F(residual_audit_test_t, accepts_after_both_audits_pass)
{
    InSequence sequence;
    expect_parent();
    EXPECT_CALL(mock_gap_audit, call(integral, parent, refinement, audited, mean_tolerance, origin_allowance))
        .WillOnce(Return(gap_result_t{}));

    EXPECT_FALSE(run());
}

struct parent_refinement_case_t
{
    char const* name;
    parent_audit_error_t reason;
};

struct residual_parent_refinement_test_t : residual_audit_test_t, WithParamInterface<parent_refinement_case_t>
{};

TEST_P(residual_parent_refinement_test_t, requests_refinement_without_probing_gaps)
{
    EXPECT_CALL(mock_parent_audit, call(integral, parent, refinement, mean_tolerance, origin_allowance))
        .WillOnce(Return(std::unexpected{GetParam().reason}));
    EXPECT_TRUE(run());
}

parent_refinement_case_t const parent_refinement_cases[] = {
    {"geometry", parent_audit_error_t::insufficient_model_geometry},
    {"construction", parent_audit_error_t::model_construction_failed},
    {"evaluation", parent_audit_error_t::model_evaluation_failed},
    {"residual", parent_audit_error_t::residual_exceeds_tolerance},
};

INSTANTIATE_TEST_SUITE_P(parent, residual_parent_refinement_test_t, ValuesIn(parent_refinement_cases),
    test_name_generator_t<parent_refinement_case_t>{});

struct gap_refinement_case_t
{
    char const* name;
    gap_audit_error_t reason;
};

struct residual_gap_refinement_test_t : residual_audit_test_t, WithParamInterface<gap_refinement_case_t>
{};

TEST_P(residual_gap_refinement_test_t, requests_refinement_after_successful_parent)
{
    InSequence sequence;
    expect_parent();
    EXPECT_CALL(mock_gap_audit, call(integral, parent, refinement, audited, mean_tolerance, origin_allowance))
        .WillOnce(Return(std::unexpected{GetParam().reason}));
    EXPECT_TRUE(run());
}

gap_refinement_case_t const gap_refinement_cases[] = {
    {"midpoint", gap_audit_error_t::no_interior_midpoint},
    {"uncertainty", gap_audit_error_t::uncertainty_not_representable},
    {"evaluation", gap_audit_error_t::model_evaluation_failed},
    {"residual", gap_audit_error_t::residual_exceeds_tolerance},
};

INSTANTIATE_TEST_SUITE_P(gaps, residual_gap_refinement_test_t, ValuesIn(gap_refinement_cases),
    test_name_generator_t<gap_refinement_case_t>{});

TEST_F(residual_audit_test_t, reports_missing_primary_samples)
{
    EXPECT_CALL(mock_parent_audit, call(integral, parent, refinement, mean_tolerance, origin_allowance))
        .WillOnce(Return(std::unexpected{parent_audit_error_t::missing_primary_samples}));
    EXPECT_THAT([&] { static_cast<void>(run()); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(error(adaptive_error_reason_t::audit_samples_missing)));
}

TEST_F(residual_audit_test_t, reports_invalid_parent_observation)
{
    EXPECT_CALL(mock_parent_audit, call(integral, parent, refinement, mean_tolerance, origin_allowance))
        .WillOnce(Return(std::unexpected{parent_audit_error_t::invalid_sample}));
    EXPECT_THAT([&] { static_cast<void>(run()); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(error(adaptive_error_reason_t::audit_sample_invalid)));
}

TEST_F(residual_audit_test_t, reports_invalid_gap_observation)
{
    InSequence sequence;
    expect_parent();
    EXPECT_CALL(mock_gap_audit, call(integral, parent, refinement, audited, mean_tolerance, origin_allowance))
        .WillOnce(Return(std::unexpected{gap_audit_error_t::invalid_sample}));
    EXPECT_THAT([&] { static_cast<void>(run()); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(error(adaptive_error_reason_t::audit_sample_invalid)));
}

TEST_F(residual_audit_test_t, propagates_parent_exception)
{
    EXPECT_CALL(mock_parent_audit, call(integral, parent, refinement, mean_tolerance, origin_allowance))
        .WillOnce(Throw(std::runtime_error{"parent failure"}));
    EXPECT_THAT([&] { static_cast<void>(run()); }, ThrowsMessage<std::runtime_error>(StrEq("parent failure")));
}

TEST_F(residual_audit_test_t, propagates_gap_exception)
{
    InSequence sequence;
    expect_parent();
    EXPECT_CALL(mock_gap_audit, call(integral, parent, refinement, audited, mean_tolerance, origin_allowance))
        .WillOnce(Throw(std::runtime_error{"gap failure"}));
    EXPECT_THAT([&] { static_cast<void>(run()); }, ThrowsMessage<std::runtime_error>(StrEq("gap failure")));
}

} // namespace
} // namespace crv::quadrature::construction
