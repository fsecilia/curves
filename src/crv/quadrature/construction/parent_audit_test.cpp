// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "parent_audit.hpp"
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <numeric>
#include <span>
#include <stdexcept>

namespace crv::quadrature::construction {
namespace {

struct parent_audit_test_t : Test
{
    using scalar_t = float_t;
    using sample_t = construction::sample_t<scalar_t>;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using evaluation_t = std::expected<scalar_t, interpolant_error_t>;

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

    using factory_result_t = std::expected<interpolant_t, interpolant_error_t>;

    struct mock_factory_t
    {
        MOCK_METHOD(factory_result_t, create, (std::span<sample_t const>), (const));
    };
    StrictMock<mock_factory_t> mock_factory;

    struct factory_t
    {
        using interpolant_t = parent_audit_test_t::interpolant_t;

        mock_factory_t* mock;

        auto operator()(std::span<sample_t const> samples) const -> factory_result_t { return mock->create(samples); }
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

    using sut_t = parent_audit_t<scalar_t, factory_t, noise_allowance_t>;
    sut_t sut{factory_t{&mock_factory}, noise_allowance_t{&mock_noise_allowance}};

    using enum parent_audit_error_t;

    static auto expect_error(sut_t::result_t const& result, parent_audit_error_t reason) -> void
    {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), reason);
    }

    segment_t parent{.left = 4.0,
        .right = 8.0,
        .coarse_integral = 24.0,
        .tolerance = 1.0,
        .depth = 0,
        .samples = {{7.0, 7.0}, {5.0, 5.0}}};
    refinement_t refinement{
        .left
        = {.left = 4.0, .right = 6.0, .coarse_integral = 10.0, .tolerance = 0.5, .depth = 1, .samples = {{5.5, 5.5}}},
        .right
        = {.left = 6.0, .right = 8.0, .coarse_integral = 14.0, .tolerance = 0.5, .depth = 1, .samples = {{6.5, 6.5}}},
        .refined_integral = 24.0,
        .refined_error = 0.0,
        .children_resolved = true,
    };
    static constexpr auto mean_tolerance = 0.25;
    origin_allowance_t<scalar_t> origin_allowance{};

    auto first() const -> scalar_t
    {
        return parent.left == 0.0 ? parent.left : std::nextafter(parent.left, parent.right);
    }
    auto last() const -> scalar_t { return std::nextafter(parent.right, parent.left); }

    auto expect_endpoints() -> void
    {
        EXPECT_CALL(integral, evaluate_integrand(first())).WillOnce(Return(first()));
        EXPECT_CALL(integral, evaluate_integrand(last())).WillOnce(Return(last()));
    }

    auto expect_factory() -> void
    {
        EXPECT_CALL(mock_factory,
            create(ElementsAre(
                sample_t{first(), first()}, sample_t{5.0, 5.0}, sample_t{7.0, 7.0}, sample_t{last(), last()})))
            .WillOnce(Return(interpolant_t{&mock_interpolant}));
    }

    // expects the allowance for the parent gap that contains both child samples
    auto expect_noise_allowance(scalar_t allowance) -> void
    {
        EXPECT_CALL(mock_noise_allowance, defect(sample_t{5.0, 5.0}, sample_t{7.0, 7.0})).WillOnce(Return(allowance));
    }
};

TEST_F(parent_audit_test_t, returns_one_parent_model_and_ordered_samples)
{
    InSequence sequence;
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.5));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    auto const result = sut(integral, parent, refinement, mean_tolerance, origin_allowance);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->model.mock, &mock_interpolant);
    EXPECT_THAT(result->samples,
        ElementsAre(sample_t{first(), first()}, sample_t{5.0, 5.0}, sample_t{7.0, 7.0}, sample_t{last(), last()}));
}

TEST_F(parent_audit_test_t, samples_exact_origin)
{
    parent.left = 0.0;
    refinement.left.left = 0.0;
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.5));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    EXPECT_TRUE(sut(integral, parent, refinement, mean_tolerance, origin_allowance).has_value());
}

TEST_F(parent_audit_test_t, reuses_parent_endpoint_and_duplicate_observations)
{
    parent.samples.push_back({first(), first()});
    parent.samples.push_back({5.0, 5.0});
    parent.samples.push_back({last(), last()});
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.5));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    EXPECT_TRUE(sut(integral, parent, refinement, mean_tolerance, origin_allowance).has_value());
}

TEST_F(parent_audit_test_t, does_not_challenge_model_at_shared_or_outer_boundary_samples)
{
    parent.samples.push_back({parent.left, -5.0});
    parent.samples.push_back({parent.right, 20.0});
    refinement.left.samples = {{parent.left, -5.0}, {5.0, 5.0}};
    refinement.right.samples = {{7.0, 7.0}, {parent.right, 20.0}};
    expect_endpoints();
    expect_factory();

    EXPECT_TRUE(sut(integral, parent, refinement, mean_tolerance, origin_allowance).has_value());
}

TEST_F(parent_audit_test_t, accepts_defect_equal_to_both_tolerances)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    EXPECT_TRUE(sut(integral, parent, refinement, mean_tolerance, origin_allowance).has_value());
}

TEST_F(parent_audit_test_t, detects_disagreement_by_integral_tolerance)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(4.75));
    expect_noise_allowance(0.0);

    expect_error(sut(integral, parent, refinement, 1.0, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, detects_disagreement_by_mean_tolerance)
{
    parent.tolerance = 2.0;
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.5));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(5.75));
    expect_noise_allowance(0.0);

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, first_parent_does_not_attenuate_mean_defect)
{
    parent.left = 0.0;
    refinement.left.left = 0.0;
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.125));
    expect_noise_allowance(0.0);

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, accepts_defect_equal_to_noise_allowance)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(4.5));
    expect_noise_allowance(1.0);
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    EXPECT_TRUE(sut(integral, parent, refinement, mean_tolerance, origin_allowance).has_value());
}

TEST_F(parent_audit_test_t, detects_defect_just_above_noise_allowance)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(4.5));
    expect_noise_allowance(std::nextafter(1.0, 0.0));

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), residual_exceeds_tolerance);
}

// From the origin, the ordinary scale of either tolerance is the parent's right bound. A first query past it widens
// both.
struct parent_audit_origin_test_t : parent_audit_test_t
{
    parent_audit_origin_test_t()
    {
        parent.left = 0.0;
        refinement.left.left = 0.0;
        origin_allowance.first_query = 32.0; // allows twice the ordinary share over [0, 8]
        expect_endpoints();
        expect_factory();
    }
};

TEST_F(parent_audit_origin_test_t, accepts_defect_equal_to_both_widened_tolerances)
{
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.0));
    EXPECT_CALL(mock_interpolant, evaluate(6.5)).WillOnce(Return(6.5));

    // the parent-node gap is 2 wide, so a defect of 0.5 equals 2 * parent.tolerance / 2
    parent.tolerance = 0.5;
    EXPECT_TRUE(sut(integral, parent, refinement, 0.25, origin_allowance).has_value());
}

TEST_F(parent_audit_origin_test_t, detects_disagreement_by_widened_integral_tolerance)
{
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(4.75));
    expect_noise_allowance(0.0);

    parent.tolerance = 0.5;
    expect_error(sut(integral, parent, refinement, 1.0, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_origin_test_t, detects_disagreement_by_widened_mean_tolerance)
{
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(4.75));
    expect_noise_allowance(0.0);

    parent.tolerance = 10.0;
    expect_error(sut(integral, parent, refinement, 0.25, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, halves_tolerances_before_first_query)
{
    // defects of 0.5 meet both ordinary tolerances, as accepts_defect_equal_to_both_tolerances shows
    origin_allowance.first_query = 5.0;
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(5.0));
    expect_noise_allowance(0.0);

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, reports_unrepresentable_model)
{
    expect_endpoints();
    EXPECT_CALL(mock_factory, create(_))
        .WillOnce(Return(std::unexpected{interpolant_error_t::weight_not_representable}));

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), model_construction_failed);
}

TEST_F(parent_audit_test_t, reports_unrepresentable_evaluation)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5))
        .WillOnce(Return(std::unexpected{interpolant_error_t::evaluation_not_representable}));

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), model_evaluation_failed);
}

TEST_F(parent_audit_test_t, reports_nonfinite_model_value)
{
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(limits_t::infinity()));

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), model_evaluation_failed);
}

TEST_F(parent_audit_test_t, reports_overflowing_defect)
{
    refinement.left.samples.front().value = limits_t::max();
    expect_endpoints();
    expect_factory();
    EXPECT_CALL(mock_interpolant, evaluate(5.5)).WillOnce(Return(-limits_t::max()));

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), residual_exceeds_tolerance);
}

TEST_F(parent_audit_test_t, reports_missing_parent_samples)
{
    parent.samples.clear();
    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), missing_primary_samples);
}

TEST_F(parent_audit_test_t, reports_missing_child_samples)
{
    refinement.right.samples.clear();
    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), missing_primary_samples);
}

TEST_F(parent_audit_test_t, reports_collapsed_model_domain)
{
    parent.right = std::nextafter(std::nextafter(parent.left, 8.0), 8.0);
    auto const midpoint = std::midpoint(parent.left, parent.right);
    parent.samples = {{midpoint, midpoint}};
    refinement.left.right = midpoint;
    refinement.left.samples = {{midpoint, midpoint}};
    refinement.right.left = midpoint;
    refinement.right.right = parent.right;
    refinement.right.samples = {{midpoint, midpoint}};

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), insufficient_model_geometry);
}

TEST_F(parent_audit_test_t, rejects_nonfinite_parent_coordinate_before_sorting)
{
    parent.samples.front().position = limits_t::quiet_NaN();
    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), invalid_sample);
}

TEST_F(parent_audit_test_t, rejects_conflicting_parent_samples)
{
    parent.samples.push_back({5.0, 9.0});
    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), invalid_sample);
}

TEST_F(parent_audit_test_t, rejects_conflicting_child_sample_at_parent_node)
{
    refinement.left.samples = {{5.0, 9.0}};
    expect_endpoints();
    expect_factory();

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), invalid_sample);
}

TEST_F(parent_audit_test_t, rejects_nonfinite_child_sample)
{
    refinement.left.samples.front().value = limits_t::infinity();
    expect_endpoints();
    expect_factory();

    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), invalid_sample);
}

TEST_F(parent_audit_test_t, rejects_nonfinite_endpoint)
{
    EXPECT_CALL(integral, evaluate_integrand(first())).WillOnce(Return(limits_t::infinity()));
    expect_error(sut(integral, parent, refinement, mean_tolerance, origin_allowance), invalid_sample);
}

TEST_F(parent_audit_test_t, propagates_integrand_failure)
{
    EXPECT_CALL(integral, evaluate_integrand(first())).WillOnce(Throw(std::runtime_error{"integrand failed"}));
    EXPECT_THROW(
        static_cast<void>(sut(integral, parent, refinement, mean_tolerance, origin_allowance)), std::runtime_error);
}

} // namespace
} // namespace crv::quadrature::construction
