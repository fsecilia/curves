// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gap_audit.hpp"
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <stdexcept>

namespace crv::quadrature::construction {
namespace {

struct gap_audit_test_t : Test
{
    using scalar_t = float_t;
    using sample_t = construction::sample_t<scalar_t>;
    using samples_t = construction::samples_t<scalar_t>;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using evaluation_t = std::expected<scalar_t, interpolant_error_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    struct mock_interpolant_t
    {
        MOCK_METHOD(evaluation_t, evaluate, (scalar_t), (const));
    };
    StrictMock<mock_interpolant_t> mock_interpolant;

    struct interpolant_t
    {
        mock_interpolant_t* mock;

        auto operator()(scalar_t x) const -> evaluation_t { return mock->evaluate(x); }
    };

    struct audited_model_t
    {
        interpolant_t model;
        samples_t samples;
    };

    struct mock_integral_t
    {
        MOCK_METHOD(scalar_t, evaluate_integrand, (scalar_t), (const));
    };
    StrictMock<mock_integral_t> integral;

    struct mock_noise_allowance_t
    {
        MOCK_METHOD(scalar_t, defect, (sample_t const&, sample_t const&), (const));
    };
    StrictMock<mock_noise_allowance_t> mock_noise_allowance;

    struct noise_allowance_t
    {
        mock_noise_allowance_t* mock;

        auto defect(sample_t const& left, sample_t const& right) const -> scalar_t { return mock->defect(left, right); }
    };

    using sut_t = gap_audit_t<scalar_t, noise_allowance_t>;
    sut_t sut{noise_allowance_t{&mock_noise_allowance}};
    using enum gap_audit_error_t;

    static constexpr auto mean_tolerance = 0.5;
    origin_allowance_t<scalar_t> origin_allowance{};
    scalar_t const last = std::nextafter(8.0, 0.0);

    segment_t parent{.left = 0.0,
        .right = 8.0,
        .coarse_integral = 12.0,
        .tolerance = 2.0,
        .depth = 0,
        .samples = {{1.0, 0.0}, {4.0, 2.0}}};
    refinement_t refinement{
        .left = {.left = 0.0,
            .right = 4.0,
            .coarse_integral = 4.0,
            .tolerance = 1.0,
            .depth = 1,
            .samples = {{3.0, 2.0}, {1.0, 0.0}}},
        .right = {.left = 4.0,
            .right = 8.0,
            .coarse_integral = 8.0,
            .tolerance = 1.0,
            .depth = 1,
            .samples = {{6.0, 2.0}, {4.0, 2.0}}},
        .refined_integral = 12.0,
        .refined_error = 0.0,
        .children_resolved = true,
    };
    audited_model_t audited{{&mock_interpolant}, {{0.0, 0.0}, {1.0, 0.0}, {4.0, 2.0}, {last, 2.0}}};

    auto expect_probe(scalar_t position, scalar_t value, scalar_t predicted) -> void
    {
        EXPECT_CALL(integral, evaluate_integrand(position)).WillOnce(Return(value));
        EXPECT_CALL(mock_interpolant, evaluate(position)).WillOnce(Return(predicted));
    }

    // The strict mock proves that a second probe still uses the allowance of the original gap.
    auto expect_noise_allowance(sample_t left, sample_t right, scalar_t allowance) -> void
    {
        EXPECT_CALL(mock_noise_allowance, defect(left, right)).WillOnce(Return(allowance));
    }

    auto run(scalar_t tolerance = mean_tolerance) -> sut_t::result_t
    {
        return sut(integral, parent, refinement, audited, tolerance, origin_allowance);
    }
};

TEST_F(gap_audit_test_t, skips_constant_gaps)
{
    for (auto& point : audited.samples) point.value = 2.0;
    for (auto& point : refinement.left.samples) point.value = 2.0;
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, skips_gap_with_uncertainty_equal_to_tolerances)
{
    refinement.left.tolerance = 4.0;
    EXPECT_TRUE(run(2.0).has_value());
}

TEST_F(gap_audit_test_t, uses_union_of_observations_and_skips_unnecessary_second_probe)
{
    InSequence sequence;
    expect_probe(2.0, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, probes_left_half_when_uncertainties_tie)
{
    InSequence sequence;
    expect_probe(2.0, 1.0, 1.0);
    expect_probe(1.5, 0.5, 0.5);
    EXPECT_TRUE(run(0.25).has_value());
}

TEST_F(gap_audit_test_t, probes_half_with_greater_left_uncertainty)
{
    InSequence sequence;
    expect_probe(2.0, 1.5, 1.5);
    expect_probe(1.5, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, probes_half_with_greater_right_uncertainty)
{
    InSequence sequence;
    expect_probe(2.0, 0.5, 0.5);
    expect_probe(2.5, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, uses_absolute_variation_for_descending_data)
{
    for (auto& point : audited.samples) point.value = 2.0 - point.value;
    for (auto& point : refinement.left.samples) point.value = 2.0 - point.value;
    for (auto& point : refinement.right.samples) point.value = 2.0 - point.value;
    InSequence sequence;
    expect_probe(2.0, 0.5, 0.5);
    expect_probe(1.5, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, detects_integral_defect_at_first_probe)
{
    expect_probe(2.0, 1.0, 0.25);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 0.0);
    EXPECT_EQ(run(2.0), std::unexpected{residual_exceeds_tolerance});
}

TEST_F(gap_audit_test_t, detects_mean_integrand_defect_at_first_probe)
{
    refinement.left.tolerance = 10.0;
    expect_probe(2.0, 1.0, 0.25);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 0.0);
    EXPECT_EQ(run(), std::unexpected{residual_exceeds_tolerance});
}

TEST_F(gap_audit_test_t, retains_original_gap_scale_for_second_probe)
{
    refinement.left.tolerance = 0.5;
    InSequence sequence;
    expect_probe(2.0, 1.5, 1.5);
    expect_probe(1.5, 1.0, 0.625);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 0.0);
    EXPECT_EQ(run(2.0), std::unexpected{residual_exceeds_tolerance});
}

TEST_F(gap_audit_test_t, accepts_probe_defects_equal_to_noise_allowance)
{
    InSequence sequence;
    expect_probe(2.0, 1.5, 0.5);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 1.0);
    expect_probe(1.5, 1.0, 0.0);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, detects_probe_defect_just_above_noise_allowance)
{
    expect_probe(2.0, 1.5, 0.5);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, std::nextafter(1.0, 0.0));
    EXPECT_EQ(run(), std::unexpected{residual_exceeds_tolerance});
}

TEST_F(gap_audit_test_t, uses_right_child_tolerance)
{
    audited.samples = {{0.0, 0.0}, {4.0, 0.0}, {5.0, 0.0}, {last, 2.0}};
    refinement.left.samples = {{2.0, 0.0}};
    refinement.left.tolerance = 10.0;
    refinement.right.samples = {{7.0, 2.0}};
    refinement.right.tolerance = 0.25;
    expect_probe(6.0, 1.0, 0.5);
    expect_noise_allowance({5.0, 0.0}, {7.0, 2.0}, 0.0);
    EXPECT_EQ(run(2.0), std::unexpected{residual_exceeds_tolerance});
}

// The parent starts at 0, so a first query of 32 doubles its share, and every mean is then taken from 16.
TEST_F(gap_audit_test_t, first_query_widens_tolerances_from_origin)
{
    origin_allowance.first_query = 32.0;
    expect_probe(2.0, 1.0, 0.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, detects_integral_defect_by_widened_tolerance)
{
    origin_allowance.first_query = 32.0;
    expect_probe(2.0, 1.0, -0x1p-40);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 0.0);
    EXPECT_EQ(run(2.0), std::unexpected{residual_exceeds_tolerance});
}

TEST_F(gap_audit_test_t, detects_mean_integrand_defect_by_widened_tolerance)
{
    origin_allowance.first_query = 32.0;
    refinement.left.tolerance = 10.0;
    expect_probe(2.0, 1.0, -0x1p-40);
    expect_noise_allowance({1.0, 0.0}, {3.0, 2.0}, 0.0);
    EXPECT_EQ(run(), std::unexpected{residual_exceeds_tolerance});
}

// The right child does not touch 0, but it shares its parent's allowance until it is assessed in turn.
TEST_F(gap_audit_test_t, right_child_inherits_parent_allowance)
{
    origin_allowance.first_query = 32.0;
    audited.samples = {{0.0, 0.0}, {4.0, 0.0}, {5.0, 0.0}, {last, 2.0}};
    refinement.left.samples = {{2.0, 0.0}};
    refinement.right.samples = {{7.0, 2.0}};
    refinement.right.tolerance = 0.5;
    expect_probe(6.0, 1.0, 0.5);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, includes_exact_child_boundary_if_not_already_observed)
{
    audited.samples = {{0.0, 0.0}, {1.0, 0.0}, {last, 2.0}};
    refinement.right.samples = {{6.0, 2.0}};
    InSequence sequence;
    EXPECT_CALL(integral, evaluate_integrand(4.0)).WillOnce(Return(2.0));
    expect_probe(2.0, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, excludes_outer_boundary_samples)
{
    parent.left = 0.5;
    refinement.left.left = parent.left;
    audited.samples.front().position = std::nextafter(parent.left, parent.right);
    refinement.left.samples.push_back({parent.left, -100.0});
    refinement.right.samples.push_back({parent.right, 100.0});
    expect_probe(2.0, 1.0, 1.0);
    EXPECT_TRUE(run().has_value());
}

TEST_F(gap_audit_test_t, rejects_conflicting_observations)
{
    refinement.left.samples.push_back({3.0, 1.75});
    EXPECT_EQ(run(), std::unexpected{invalid_sample});
}

TEST_F(gap_audit_test_t, rejects_nonfinite_added_boundary)
{
    audited.samples = {{0.0, 0.0}, {1.0, 0.0}, {last, 2.0}};
    refinement.right.samples = {{6.0, 2.0}};
    EXPECT_CALL(integral, evaluate_integrand(4.0)).WillOnce(Return(limits_t::infinity()));
    EXPECT_EQ(run(), std::unexpected{invalid_sample});
}

TEST_F(gap_audit_test_t, rejects_nonfinite_probe)
{
    EXPECT_CALL(integral, evaluate_integrand(2.0)).WillOnce(Return(limits_t::quiet_NaN()));
    EXPECT_EQ(run(), std::unexpected{invalid_sample});
}

TEST_F(gap_audit_test_t, propagates_integrand_failure)
{
    EXPECT_CALL(integral, evaluate_integrand(2.0)).WillOnce(Throw(std::runtime_error{"integrand failed"}));
    EXPECT_THROW(static_cast<void>(run()), std::runtime_error);
}

TEST_F(gap_audit_test_t, reports_unrepresentable_model_evaluation)
{
    EXPECT_CALL(integral, evaluate_integrand(2.0)).WillOnce(Return(1.0));
    EXPECT_CALL(mock_interpolant, evaluate(2.0))
        .WillOnce(Return(std::unexpected{interpolant_error_t::evaluation_not_representable}));
    EXPECT_EQ(run(), std::unexpected{model_evaluation_failed});
}

TEST_F(gap_audit_test_t, reports_unrepresentable_uncertainty)
{
    audited.samples
        = {{0.0, -limits_t::max()}, {1.0, -limits_t::max()}, {4.0, limits_t::max()}, {last, limits_t::max()}};
    refinement.left.samples = {{3.0, limits_t::max()}};
    refinement.right.samples = {{6.0, limits_t::max()}};
    EXPECT_EQ(run(), std::unexpected{uncertainty_not_representable});
}

TEST_F(gap_audit_test_t, reports_significant_gap_without_interior_midpoint)
{
    refinement.left.samples = {{std::nextafter(1.0, 3.0), 2.0}};
    EXPECT_EQ(run(), std::unexpected{no_interior_midpoint});
}

TEST_F(gap_audit_test_t, reports_significant_half_without_interior_midpoint)
{
    auto const mid = std::nextafter(1.0, 3.0);
    refinement.left.samples = {{std::nextafter(mid, 3.0), 2.0}};
    expect_probe(mid, 1.0, 1.0);
    EXPECT_EQ(run(0.25), std::unexpected{no_interior_midpoint});
}

TEST_F(gap_audit_test_t, detects_mean_defect_when_area_uncertainty_underflows)
{
    auto const unit = limits_t::denorm_min();
    parent.right = 16 * unit;
    refinement.left.right = 8 * unit;
    refinement.left.tolerance = 0.0;
    refinement.left.samples = {{2 * unit, 0.25}};
    refinement.right.left = 8 * unit;
    refinement.right.right = parent.right;
    refinement.right.samples = {{12 * unit, 0.25}};
    audited.samples = {{0.0, 0.0}, {8 * unit, 0.25}, {15 * unit, 0.25}};

    expect_probe(unit, 0.125, 0.0);
    expect_noise_allowance({0.0, 0.0}, {2 * unit, 0.25}, 0.0);
    EXPECT_EQ(run(0.0625), std::unexpected{residual_exceeds_tolerance});
}

} // namespace
} // namespace crv::quadrature::construction
