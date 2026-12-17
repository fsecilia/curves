// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "residual_estimator.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <gmock/gmock.h>
#include <limits>
#include <vector>

namespace crv::spline {
namespace {

using scalar_t = float_t;

using x_t = fixed_t<int64_t, 52>;

constexpr auto left = x_t{3};
constexpr auto right = x_t{10};
constexpr auto midpoint = left + ((right - left) >> 1);

// This is technically not a metric because it is signed, but for the tests concerned, it is always positive when
// needed, and negative only in the case testing against nonnegative metrics.
struct uniform_metric_t
{
    constexpr auto operator()(scalar_t target, scalar_t approximation) const noexcept -> scalar_t
    {
        return target - approximation;
    }
};

constexpr auto weight = 2.0;
struct linear_weight_function_t
{
    constexpr auto operator()(scalar_t node) const noexcept -> scalar_t { return node * weight; }
};

//
// residual maxima
//

namespace maximum_error_tests {

constexpr auto max_node = 0.875;
struct fake_node_generator_t
{
    // to properly test the implementation uses max() correctly, the final node must not be the max node
    using nodes_t = std::array<scalar_t, 3>;
    static constexpr auto nodes = nodes_t{0.1, max_node, 0.5};
    constexpr auto operator()() const noexcept -> nodes_t const& { return nodes; }
};

struct spline_residual_maximum_test_t : Test
{};

TEST_F(spline_residual_maximum_test_t, identifies_maximum_error)
{
    constexpr auto target_scale = 1.1;
    constexpr auto approximant_scale = 0.9;

    struct target_t
    {
        constexpr auto gain(scalar_t node) const noexcept -> scalar_t
        {
            // keep the maximum at an interior node, not at the newly sampled right endpoint
            return node * (node == from_fixed<scalar_t>(right) ? approximant_scale : target_scale);
        }
    };
    constexpr auto target = target_t{};
    auto approximant = [](x_t node) constexpr { return from_fixed<scalar_t>(node) * approximant_scale; };
    using sut_t = residual_estimator_t<scalar_t, fake_node_generator_t, uniform_metric_t, linear_weight_function_t>;
    constexpr auto sut = sut_t{.generate_nodes = {}, .measure_error = {}, .apply_weight = {}};

    constexpr auto domain_node = scalar_t{9.125};
    constexpr auto expected_max_scale = domain_node;
    constexpr auto expected_metric_error = domain_node * target_scale - domain_node * approximant_scale;
    constexpr auto expected_weight = from_fixed<scalar_t>(midpoint) * weight;

    auto const actual = sut(target, approximant, left, midpoint, right);
    auto const expected = residual_t<scalar_t>{.metric_error = expected_metric_error,
        .weighted_error = expected_metric_error * expected_weight,
        .scale = expected_max_scale * target_scale};

    EXPECT_EQ(actual, expected);
}

} // namespace maximum_error_tests

//
// fixed coordinate sampling
//

struct spline_residual_estimator_test_t : Test
{
    struct node_generator_t
    {
        scalar_t node = 0.5;
        constexpr auto operator()() const noexcept -> std::array<scalar_t, 1> { return {node}; }
    };

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(scalar_t, gain, (scalar_t), (const));
    };
    StrictMock<mock_target_t> mock_target;

    struct mock_approximant_t
    {
        virtual ~mock_approximant_t() = default;
        MOCK_METHOD(scalar_t, call, (x_t), (const, noexcept));
    };
    StrictMock<mock_approximant_t> mock_approximant;

    using sut_t = residual_estimator_t<scalar_t, node_generator_t, uniform_metric_t, linear_weight_function_t>;
    sut_t sut{.generate_nodes = {}, .measure_error = {}, .apply_weight = {}};
    auto approximant() const noexcept
    {
        return [this](x_t node) noexcept { return mock_approximant.call(node); };
    }

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{97};

    auto expect_failure(x_t node) -> void
    {
        EXPECT_CALL(mock_approximant, call(node)).WillOnce(Return(1.0));
        EXPECT_CALL(mock_target, gain(from_fixed<scalar_t>(node))).WillOnce(Throw(failure));
    }

    static constexpr auto quantum = x_t::literal(1);

    auto expect_sample(x_t node, scalar_t target_gain, scalar_t approximation) -> void
    {
        EXPECT_CALL(mock_approximant, call(node)).WillOnce(Return(approximation));
        EXPECT_CALL(mock_target, gain(from_fixed<scalar_t>(node))).WillOnce(Return(target_gain));
    }
};

TEST_F(spline_residual_estimator_test_t, rounds_node_before_both_evaluations)
{
    auto const end = x_t::literal(3);
    sut.generate_nodes.node = 0.6;
    expect_sample(x_t{0}, 1.0, 1.0);
    expect_sample(quantum + quantum, 1.125, 1.125);
    expect_sample(end, 1.25, 1.25);

    EXPECT_EQ(sut(mock_target, approximant(), x_t{0}, quantum, end).metric_error, 0.0);
}

TEST_F(spline_residual_estimator_test_t, skips_interior_node_rounding_to_left_endpoint)
{
    sut.generate_nodes.node = 0.4;
    expect_sample(x_t{0}, 1.0, 1.0);
    expect_sample(quantum, 1.125, 1.125);

    EXPECT_EQ(sut(mock_target, approximant(), x_t{0}, x_t{0}, quantum).metric_error, 0.0);
}

TEST_F(spline_residual_estimator_test_t, skips_interior_node_rounding_to_right_endpoint)
{
    sut.generate_nodes.node = 0.6;
    expect_sample(x_t{0}, 1.0, 1.0);
    expect_sample(quantum, 1.125, 1.125);

    EXPECT_EQ(sut(mock_target, approximant(), x_t{0}, x_t{0}, quantum).metric_error, 0.0);
}

TEST_F(spline_residual_estimator_test_t, preserves_fixed_node_when_hosted_coordinates_coalesce)
{
    auto const start = x_t{128} + quantum;
    auto const node = start + quantum;
    auto const end = node + quantum;
    {
        InSequence sequence;
        expect_sample(start, 1.0, 1.0);
        expect_sample(node, 1.0, 1.0);
        expect_sample(end, 1.0, 1.0);
    }

    EXPECT_EQ(sut(mock_target, approximant(), start, node, end).metric_error, 0.0);
}

TEST_F(spline_residual_estimator_test_t, rounds_local_offset_without_rounding_absolute_coordinate)
{
    auto const start = x_t{128};
    auto const node = start + quantum;
    auto const end = start + x_t::literal(3);
    sut.generate_nodes.node = 0.4;
    {
        InSequence sequence;
        expect_sample(start, 1.0, 1.0);
        expect_sample(node, 1.25, 1.0);
        expect_sample(end, 1.0, 1.0);
    }

    EXPECT_EQ(sut(mock_target, approximant(), start, node, end).metric_error, 0.25);
}

TEST_F(spline_residual_estimator_test_t, includes_left_endpoint_in_maximum_error_and_scale)
{
    expect_sample(left, 4.0, 3.5);
    expect_sample(midpoint, 2.0, 1.875);
    expect_sample(right, 3.0, 2.75);

    auto const expected = residual_t<scalar_t>{
        .metric_error = 0.5, .weighted_error = 0.5 * from_fixed<scalar_t>(midpoint) * weight, .scale = 4.0};
    EXPECT_EQ(sut(mock_target, approximant(), left, midpoint, right), expected);
}

TEST_F(spline_residual_estimator_test_t, includes_right_endpoint_in_maximum_error_and_scale)
{
    expect_sample(left, 3.0, 2.75);
    expect_sample(midpoint, 2.0, 1.875);
    expect_sample(right, 4.0, 3.5);

    auto const expected = residual_t<scalar_t>{
        .metric_error = 0.5, .weighted_error = 0.5 * from_fixed<scalar_t>(midpoint) * weight, .scale = 4.0};
    EXPECT_EQ(sut(mock_target, approximant(), left, midpoint, right), expected);
}

TEST_F(spline_residual_estimator_test_t, left_endpoint_propagates_target_exception)
{
    InSequence sequence;
    expect_failure(left);
    EXPECT_THAT([&] { sut(mock_target, approximant(), left, midpoint, right); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(spline_residual_estimator_test_t, snapped_interior_node_propagates_target_exception)
{
    auto const end = x_t::literal(3);
    sut.generate_nodes.node = 0.6;
    InSequence sequence;
    expect_sample(x_t{0}, 1.0, 1.0);
    expect_failure(quantum + quantum);
    EXPECT_THAT([&] { sut(mock_target, approximant(), x_t{0}, quantum, end); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(spline_residual_estimator_test_t, right_endpoint_propagates_target_exception)
{
    InSequence sequence;
    expect_sample(left, 1.0, 1.0);
    expect_sample(midpoint, 1.0, 1.0);
    expect_failure(right);
    EXPECT_THAT([&] { sut(mock_target, approximant(), left, midpoint, right); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

//
// target gain admission
//

TEST_F(spline_residual_estimator_test_t, accepts_finite_negative_gain)
{
    expect_sample(left, -1.0, -1.25);
    expect_sample(midpoint, -4.0, -4.5);
    expect_sample(right, -2.0, -2.0);

    auto const expected = residual_t<scalar_t>{
        .metric_error = 0.5, .weighted_error = 0.5 * from_fixed<scalar_t>(midpoint) * weight, .scale = 4.0};
    EXPECT_EQ(sut(mock_target, approximant(), left, midpoint, right), expected);
}

struct nonfinite_gain_case_t
{
    char const* name;
    scalar_t value;
};

// The mock target breaks the finite-gain promise that the project's own targets make. The strict mocks prove that the
// rejected gain never reaches the metric and that sampling stops there.
struct spline_residual_estimator_admission_test_t : spline_residual_estimator_test_t,
                                                    WithParamInterface<nonfinite_gain_case_t>
{
    struct mock_metric_t
    {
        virtual ~mock_metric_t() = default;
        MOCK_METHOD(scalar_t, call, (scalar_t, scalar_t), (const));
    };
    StrictMock<mock_metric_t> mock_metric;

    struct metric_t
    {
        mock_metric_t* mock;
        auto operator()(scalar_t target, scalar_t approximation) const -> scalar_t
        {
            return mock->call(target, approximation);
        }
    };

    using admission_sut_t = residual_estimator_t<scalar_t, node_generator_t, metric_t, linear_weight_function_t>;
    admission_sut_t const admission_sut{
        .generate_nodes = {}, .measure_error = {.mock = &mock_metric}, .apply_weight = {}};

    auto expect_measured_sample(x_t node) -> void
    {
        expect_sample(node, 1.0, 1.0);
        EXPECT_CALL(mock_metric, call(1.0, 1.0)).WillOnce(Return(0.0));
    }

    auto expect_rejected_sample(x_t node) -> void { expect_sample(node, GetParam().value, 1.0); }

    auto expect_rejection(x_t node) const -> void
    {
        using error_t = curve_target_error_t<scalar_t>;
        EXPECT_THAT([&] { admission_sut(mock_target, approximant(), left, midpoint, right); },
            throws_diagnostic<error_t>(error_t{.reason = curve_target_error_reason_t::primal_not_finite,
                .operation = curve_target_operation_t::gain,
                .coordinate = from_fixed<scalar_t>(node)}));
    }
};

TEST_P(spline_residual_estimator_admission_test_t, rejects_left_endpoint)
{
    InSequence sequence;
    expect_rejected_sample(left);
    expect_rejection(left);
}

TEST_P(spline_residual_estimator_admission_test_t, rejects_interior_node)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_rejected_sample(midpoint);
    expect_rejection(midpoint);
}

TEST_P(spline_residual_estimator_admission_test_t, rejects_right_endpoint)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_measured_sample(midpoint);
    expect_rejected_sample(right);
    expect_rejection(right);
}

nonfinite_gain_case_t const nonfinite_gain_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN()},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity()},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_admission_test_t, ValuesIn(nonfinite_gain_cases),
    test_name_generator_t<nonfinite_gain_case_t>{});

//
// death tests
//

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

struct spline_residual_estimator_death_test_t : Test
{
    struct single_point_node_generator_t
    {
        using nodes_t = std::vector<scalar_t>;

        scalar_t node = 0.5;

        constexpr auto operator()() const noexcept -> nodes_t { return {node}; }
    };

    static constexpr auto approximant = [](x_t) constexpr { return scalar_t{0.0}; };

    using sut_t
        = residual_estimator_t<scalar_t, single_point_node_generator_t, uniform_metric_t, linear_weight_function_t>;
};

// metrics, by definition, must assign a nonnegative value, and sut asserts this
TEST_F(spline_residual_estimator_death_test_t, metrics_must_be_positive)
{
    constexpr auto sut = sut_t{.generate_nodes = {}, .measure_error = {}, .apply_weight = {}};

    struct target_t
    {
        constexpr auto gain(scalar_t node) const noexcept -> scalar_t { return -node; }
    };
    EXPECT_DEBUG_DEATH(sut(target_t{}, approximant, left, midpoint, right), "nonnegative");
}

// nodes must be in (0, 1)
struct spline_residual_estimator_test_node_endpoints_t : spline_residual_estimator_death_test_t
{
    struct target_t
    {
        constexpr auto gain(scalar_t node) const noexcept -> scalar_t { return node; }
    };
    static constexpr auto target = target_t{};
};

TEST_F(spline_residual_estimator_test_node_endpoints_t, nodes_excludes_left_endpoint)
{
    constexpr auto sut = sut_t{.generate_nodes = {.node = 0.0}, .measure_error = {}, .apply_weight = {}};
    EXPECT_DEBUG_DEATH(sut(target, approximant, left, midpoint, right), "in \\(0, 1\\)");
}

TEST_F(spline_residual_estimator_test_node_endpoints_t, nodes_excludes_right_endpoint)
{
    constexpr auto sut = sut_t{.generate_nodes = {.node = 1.0}, .measure_error = {}, .apply_weight = {}};
    EXPECT_DEBUG_DEATH(sut(target, approximant, left, midpoint, right), "in \\(0, 1\\)");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::spline
