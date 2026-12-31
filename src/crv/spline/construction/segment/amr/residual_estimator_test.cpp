// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "residual_estimator.hpp"
#include <crv/spline/construction/segment/amr/error_metric.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <generator>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <ranges>
#include <vector>

namespace crv::spline {
namespace {

using scalar_t = float_t;

using x_t = fixed_t<int64_t, 52>;

constexpr auto left = x_t{3};
constexpr auto right = x_t{10};
constexpr auto midpoint = left + ((right - left) >> 1);

// This is technically not a metric because it is signed, but every test that uses it keeps the target at or above the
// approximation.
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
    auto const expected_weight = from_fixed<scalar_t>(midpoint) * weight;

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
// signed gains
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

struct nonfinite_case_t
{
    char const* name;
    scalar_t value;
};

nonfinite_case_t const nonfinite_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN()},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity()},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity()},
};

// The mocks break the promises that the project's own dependencies make. The strict mocks prove that a rejected value
// never reaches the next step and that measurement stops there.
struct spline_residual_estimator_admission_test_t : spline_residual_estimator_test_t
{
    using error_t = residual_error_t<scalar_t, x_t>;
    using reason_t = residual_error_reason_t;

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

    struct mock_weight_function_t
    {
        virtual ~mock_weight_function_t() = default;
        MOCK_METHOD(scalar_t, call, (scalar_t), (const));
    };
    StrictMock<mock_weight_function_t> mock_weight_function;

    struct weight_function_t
    {
        mock_weight_function_t* mock;
        auto operator()(scalar_t node) const -> scalar_t { return mock->call(node); }
    };

    using admission_sut_t = residual_estimator_t<scalar_t, node_generator_t, metric_t, weight_function_t>;
    admission_sut_t const admission_sut{
        .generate_nodes = {}, .measure_error = {.mock = &mock_metric}, .apply_weight = {.mock = &mock_weight_function}};

    auto measure() const -> residual_t<scalar_t>
    {
        return admission_sut(mock_target, approximant(), left, midpoint, right);
    }

    auto expect_measured_sample(x_t node, scalar_t metric_error = 0.0) -> void
    {
        expect_sample(node, 1.0, 1.0);
        EXPECT_CALL(mock_metric, call(1.0, 1.0)).WillOnce(Return(metric_error));
    }

    auto expect_measured_samples(scalar_t metric_error = 0.0) -> void
    {
        expect_measured_sample(left, metric_error);
        expect_measured_sample(midpoint, metric_error);
        expect_measured_sample(right, metric_error);
    }

    auto expect_weight(scalar_t weight) -> void
    {
        EXPECT_CALL(mock_weight_function, call(from_fixed<scalar_t>(midpoint))).WillOnce(Return(weight));
    }

    // NaN payloads do not compare equal, so nonfinite values are matched by classification
    static auto matches(reason_t reason, std::optional<x_t> sample, scalar_t value) -> Matcher<error_t const&>
    {
        auto const value_matcher = std::isnan(value)
            ? Matcher<scalar_t>{Truly([](scalar_t v) { return std::isnan(v); })}
            : Matcher<scalar_t>{Eq(value)};
        return AllOf(Field(&error_t::reason, reason), Field(&error_t::left, left), Field(&error_t::right, right),
            Field(&error_t::sample, sample), Field(&error_t::value, value_matcher));
    }

    auto expect_rejection(reason_t reason, std::optional<x_t> sample, scalar_t value) const -> void
    {
        EXPECT_THAT([&] { measure(); }, throws_diagnostic<error_t>(matches(reason, sample, value)));
    }
};

//
// target gain admission
//

struct spline_residual_estimator_gain_admission_test_t : spline_residual_estimator_admission_test_t,
                                                         WithParamInterface<nonfinite_case_t>
{
    auto expect_rejected_sample(x_t node) -> void { expect_sample(node, GetParam().value, 1.0); }

    // the target's own diagnostic is kept, not converted to a residual diagnostic
    auto expect_target_rejection(x_t node) const -> void
    {
        using target_error_t = target::curve_target_error_t<scalar_t>;
        EXPECT_THAT([&] { measure(); },
            throws_diagnostic<target_error_t>(
                target_error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
                    .operation = target::curve_target_operation_t::gain,
                    .coordinate = from_fixed<scalar_t>(node)}));
    }
};

TEST_P(spline_residual_estimator_gain_admission_test_t, rejects_left_endpoint)
{
    InSequence sequence;
    expect_rejected_sample(left);
    expect_target_rejection(left);
}

TEST_P(spline_residual_estimator_gain_admission_test_t, rejects_interior_node)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_rejected_sample(midpoint);
    expect_target_rejection(midpoint);
}

TEST_P(spline_residual_estimator_gain_admission_test_t, rejects_right_endpoint)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_measured_sample(midpoint);
    expect_rejected_sample(right);
    expect_target_rejection(right);
}

INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_gain_admission_test_t, ValuesIn(nonfinite_cases),
    test_name_generator_t<nonfinite_case_t>{});

//
// standard node admission
//

struct spline_residual_estimator_node_admission_test_t : spline_residual_estimator_admission_test_t,
                                                         WithParamInterface<nonfinite_case_t>
{};

// the strict mocks prove the node is neither converted nor evaluated, and nothing later runs
TEST_P(spline_residual_estimator_node_admission_test_t, rejects_before_conversion)
{
    auto const node = GetParam().value;
    auto const sut = admission_sut_t{.generate_nodes = {.node = node},
        .measure_error = {.mock = &mock_metric},
        .apply_weight = {.mock = &mock_weight_function}};
    expect_measured_sample(left);
    EXPECT_THAT([&] { sut(mock_target, approximant(), left, midpoint, right); },
        throws_diagnostic<error_t>(matches(reason_t::standard_node_invalid, std::nullopt, node)));
}

nonfinite_case_t const invalid_node_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN()},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity()},
    {"negative", -0.25},
    {"zero", 0.0},
    {"one", 1.0},
    {"above_one", 1.25},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_node_admission_test_t, ValuesIn(invalid_node_cases),
    test_name_generator_t<nonfinite_case_t>{});

struct spline_residual_estimator_later_node_test_t : spline_residual_estimator_admission_test_t
{
    struct two_node_generator_t
    {
        auto operator()() const -> std::vector<scalar_t> { return {0.5, 1.0}; }
    };
};

// earlier valid nodes are sampled; the invalid node stops measurement before the right endpoint and the weight
TEST_F(spline_residual_estimator_later_node_test_t, rejects_after_earlier_samples)
{
    auto const sut = residual_estimator_t<scalar_t, two_node_generator_t, metric_t, weight_function_t>{
        .generate_nodes = {}, .measure_error = {.mock = &mock_metric}, .apply_weight = {.mock = &mock_weight_function}};
    {
        InSequence sequence;
        expect_measured_sample(left);
        expect_measured_sample(midpoint);
    }
    EXPECT_THAT([&] { sut(mock_target, approximant(), left, midpoint, right); },
        throws_diagnostic<error_t>(matches(reason_t::standard_node_invalid, std::nullopt, 1.0)));
}

// nodes are traversed once, so a single-pass range samples the same nodes as a container
struct spline_residual_estimator_single_pass_test_t : spline_residual_estimator_admission_test_t
{
    struct single_pass_node_generator_t
    {
        auto operator()() const -> std::generator<scalar_t> { co_yield 0.5; }
    };
    static_assert(!std::ranges::forward_range<std::generator<scalar_t>>);
};

TEST_F(spline_residual_estimator_single_pass_test_t, samples_every_node)
{
    auto const sut = residual_estimator_t<scalar_t, single_pass_node_generator_t, metric_t, weight_function_t>{
        .generate_nodes = {}, .measure_error = {.mock = &mock_metric}, .apply_weight = {.mock = &mock_weight_function}};
    {
        InSequence sequence;
        expect_measured_samples(0.5);
        expect_weight(2.0);
    }

    EXPECT_EQ(sut(mock_target, approximant(), left, midpoint, right),
        (residual_t<scalar_t>{.metric_error = 0.5, .weighted_error = 1.0, .scale = 1.0}));
}

struct boundary_node_case_t
{
    char const* name;
    scalar_t node;
};

struct spline_residual_estimator_boundary_node_test_t : spline_residual_estimator_test_t,
                                                        WithParamInterface<boundary_node_case_t>
{};

// valid nodes that snap to an endpoint of a one-quantum interval are skipped, not rejected
TEST_P(spline_residual_estimator_boundary_node_test_t, snaps_to_endpoint)
{
    sut.generate_nodes.node = GetParam().node;
    {
        InSequence sequence;
        expect_sample(x_t{0}, 1.0, 1.0);
        expect_sample(quantum, 1.125, 1.125);
    }

    EXPECT_EQ(sut(mock_target, approximant(), x_t{0}, x_t{0}, quantum).metric_error, 0.0);
}

boundary_node_case_t const boundary_node_cases[] = {
    {"smallest_subnormal", std::numeric_limits<scalar_t>::denorm_min()},
    {"largest_below_one", 1.0 - std::numeric_limits<scalar_t>::epsilon() / 2},
};
INSTANTIATE_TEST_SUITE_P(cases, spline_residual_estimator_boundary_node_test_t, ValuesIn(boundary_node_cases),
    test_name_generator_t<boundary_node_case_t>{});

// exercises the only case where the hosted width rounds outside the fixed storage range
//
// The width 2^63 - 1 rounds up to 2^63 as a scalar. The largest valid node still converts to an integer below 2^63, so
// the conversion is in range without admission.
struct spline_residual_estimator_storage_range_test_t : Test
{
    using wide_x_t = fixed_t<int64_t, 0>;

    static constexpr auto end = wide_x_t::literal(std::numeric_limits<int64_t>::max());
    static constexpr auto node = 1.0 - std::numeric_limits<scalar_t>::epsilon() / 2;

    struct node_generator_t
    {
        constexpr auto operator()() const noexcept -> std::array<scalar_t, 1> { return {node}; }
    };

    struct mock_approximant_t
    {
        virtual ~mock_approximant_t() = default;
        MOCK_METHOD(scalar_t, call, (wide_x_t), (const, noexcept));
    };
    StrictMock<mock_approximant_t> mock_approximant;

    struct target_t
    {
        constexpr auto gain(scalar_t) const noexcept -> scalar_t { return 1.0; }
    };

    using sut_t = residual_estimator_t<scalar_t, node_generator_t, error_metric_t, linear_weight_function_t>;
    sut_t sut{.generate_nodes = {}, .measure_error = {}, .apply_weight = {}};
};

// the end rounds up when it is converted, to a value that its storage cannot hold
TEST_F(spline_residual_estimator_storage_range_test_t, end_converts_to_a_scalar_above_its_storage)
{
    EXPECT_EQ(from_fixed<scalar_t>(end), 0x1p63);
}

TEST_F(spline_residual_estimator_storage_range_test_t, converts_largest_node_in_range)
{
    auto const interior = wide_x_t::literal(std::numeric_limits<int64_t>::max() - 1023);
    {
        InSequence sequence;
        EXPECT_CALL(mock_approximant, call(wide_x_t{0})).WillOnce(Return(1.0));
        EXPECT_CALL(mock_approximant, call(interior)).WillOnce(Return(1.0));
        EXPECT_CALL(mock_approximant, call(end)).WillOnce(Return(1.0));
    }

    auto const approximant = [this](wide_x_t x) noexcept { return mock_approximant.call(x); };
    EXPECT_EQ(sut(target_t{}, approximant, wide_x_t{0}, wide_x_t{0}, end).metric_error, 0.0);
}

//
// approximation admission
//

struct spline_residual_estimator_approximation_admission_test_t : spline_residual_estimator_admission_test_t,
                                                                  WithParamInterface<nonfinite_case_t>
{
    // the target is not evaluated for a rejected approximation
    auto expect_rejected_sample(x_t node) -> void
    {
        EXPECT_CALL(mock_approximant, call(node)).WillOnce(Return(GetParam().value));
    }
};

TEST_P(spline_residual_estimator_approximation_admission_test_t, rejects_left_endpoint)
{
    InSequence sequence;
    expect_rejected_sample(left);
    expect_rejection(reason_t::approximation_not_finite, left, GetParam().value);
}

TEST_P(spline_residual_estimator_approximation_admission_test_t, rejects_interior_node)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_rejected_sample(midpoint);
    expect_rejection(reason_t::approximation_not_finite, midpoint, GetParam().value);
}

TEST_P(spline_residual_estimator_approximation_admission_test_t, rejects_right_endpoint)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_measured_sample(midpoint);
    expect_rejected_sample(right);
    expect_rejection(reason_t::approximation_not_finite, right, GetParam().value);
}

INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_approximation_admission_test_t, ValuesIn(nonfinite_cases),
    test_name_generator_t<nonfinite_case_t>{});

struct signed_operand_case_t
{
    char const* name;
    scalar_t target_gain;
    scalar_t approximation;
};

struct spline_residual_estimator_signed_operand_test_t : spline_residual_estimator_admission_test_t,
                                                         WithParamInterface<signed_operand_case_t>
{};

// finite gains and approximations reach the metric unchanged, whatever their signs
TEST_P(spline_residual_estimator_signed_operand_test_t, passes_operands_to_metric)
{
    auto const [name, target_gain, approximation] = GetParam();
    {
        InSequence sequence;
        expect_sample(left, target_gain, approximation);
        EXPECT_CALL(mock_metric, call(target_gain, approximation)).WillOnce(Return(0.0));
        expect_measured_sample(midpoint);
        expect_measured_sample(right);
        expect_weight(1.0);
    }

    EXPECT_EQ(measure().metric_error, 0.0);
}

signed_operand_case_t const signed_operand_cases[] = {
    {"zero", 0.0, 0.0},
    {"negative_zero", -0.0, -0.0},
    {"negative", -2.5, -1.5},
    {"opposite_signs", 0.5, -0.5},
    {"opposite_signs_reversed", -0.5, 0.5},
    {"extremes", std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::lowest()},
};
INSTANTIATE_TEST_SUITE_P(cases, spline_residual_estimator_signed_operand_test_t, ValuesIn(signed_operand_cases),
    test_name_generator_t<signed_operand_case_t>{});

//
// metric admission
//

struct spline_residual_estimator_metric_admission_test_t : spline_residual_estimator_admission_test_t,
                                                           WithParamInterface<nonfinite_case_t>
{
    auto expect_rejected_sample(x_t node) -> void
    {
        expect_sample(node, 1.0, 1.0);
        EXPECT_CALL(mock_metric, call(1.0, 1.0)).WillOnce(Return(GetParam().value));
    }
};

TEST_P(spline_residual_estimator_metric_admission_test_t, rejects_left_endpoint)
{
    InSequence sequence;
    expect_rejected_sample(left);
    expect_rejection(reason_t::metric_error_invalid, left, GetParam().value);
}

// a larger earlier error would hide NaN in the maximum
TEST_P(spline_residual_estimator_metric_admission_test_t, rejects_interior_node_after_larger_error)
{
    InSequence sequence;
    expect_measured_sample(left, 4.0);
    expect_rejected_sample(midpoint);
    expect_rejection(reason_t::metric_error_invalid, midpoint, GetParam().value);
}

TEST_P(spline_residual_estimator_metric_admission_test_t, rejects_right_endpoint)
{
    InSequence sequence;
    expect_measured_sample(left);
    expect_measured_sample(midpoint);
    expect_rejected_sample(right);
    expect_rejection(reason_t::metric_error_invalid, right, GetParam().value);
}

nonfinite_case_t const invalid_metric_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN()},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity()},
    {"negative", -0.5},
    {"smallest_negative", -std::numeric_limits<scalar_t>::denorm_min()},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_metric_admission_test_t, ValuesIn(invalid_metric_cases),
    test_name_generator_t<nonfinite_case_t>{});

TEST_F(spline_residual_estimator_admission_test_t, accepts_large_finite_metric_error)
{
    auto const large = std::numeric_limits<scalar_t>::max() / 4;
    {
        InSequence sequence;
        expect_measured_samples(large);
        expect_weight(2.0);
    }

    EXPECT_EQ(measure(), (residual_t<scalar_t>{.metric_error = large, .weighted_error = large * 2.0, .scale = 1.0}));
}

// the production metric's subtraction overflows for finite operands of opposite sign
struct spline_residual_estimator_metric_overflow_test_t : spline_residual_estimator_admission_test_t
{
    using real_metric_sut_t = residual_estimator_t<scalar_t, node_generator_t, error_metric_t, weight_function_t>;
    real_metric_sut_t const real_metric_sut{
        .generate_nodes = {}, .measure_error = {}, .apply_weight = {.mock = &mock_weight_function}};

    static constexpr auto max = std::numeric_limits<scalar_t>::max();
};

TEST_F(spline_residual_estimator_metric_overflow_test_t, rejects_at_left_endpoint)
{
    expect_sample(left, max, -max);
    EXPECT_THAT([&] { real_metric_sut(mock_target, approximant(), left, midpoint, right); },
        throws_diagnostic<error_t>(
            matches(reason_t::metric_error_invalid, left, std::numeric_limits<scalar_t>::infinity())));
}

TEST_F(spline_residual_estimator_metric_overflow_test_t, rejects_at_interior_node)
{
    {
        InSequence sequence;
        expect_sample(left, 1.0, 1.0);
        expect_sample(midpoint, -max, max);
    }
    EXPECT_THAT([&] { real_metric_sut(mock_target, approximant(), left, midpoint, right); },
        throws_diagnostic<error_t>(
            matches(reason_t::metric_error_invalid, midpoint, std::numeric_limits<scalar_t>::infinity())));
}

//
// weight admission
//

struct spline_residual_estimator_weight_admission_test_t : spline_residual_estimator_admission_test_t,
                                                           WithParamInterface<nonfinite_case_t>
{};

// a zero metric error does not excuse an invalid weight
TEST_P(spline_residual_estimator_weight_admission_test_t, rejects_with_zero_metric_error)
{
    {
        InSequence sequence;
        expect_measured_samples();
        expect_weight(GetParam().value);
    }
    expect_rejection(reason_t::weight_invalid, midpoint, GetParam().value);
}

TEST_P(spline_residual_estimator_weight_admission_test_t, rejects_with_positive_metric_error)
{
    {
        InSequence sequence;
        expect_measured_samples(0.5);
        expect_weight(GetParam().value);
    }
    expect_rejection(reason_t::weight_invalid, midpoint, GetParam().value);
}

INSTANTIATE_TEST_SUITE_P(values, spline_residual_estimator_weight_admission_test_t, ValuesIn(invalid_metric_cases),
    test_name_generator_t<nonfinite_case_t>{});

// a zero weight removes priority but not the unweighted error that convergence compares
TEST_F(spline_residual_estimator_admission_test_t, zero_weight_keeps_metric_error)
{
    {
        InSequence sequence;
        expect_measured_samples(0.5);
        expect_weight(0.0);
    }

    EXPECT_EQ(measure(), (residual_t<scalar_t>{.metric_error = 0.5, .weighted_error = 0.0, .scale = 1.0}));
}

TEST_F(spline_residual_estimator_admission_test_t, zero_metric_and_scale_are_valid)
{
    {
        InSequence sequence;
        expect_sample(left, 0.0, 0.0);
        EXPECT_CALL(mock_metric, call(0.0, 0.0)).WillOnce(Return(0.0));
        expect_sample(midpoint, 0.0, 0.0);
        EXPECT_CALL(mock_metric, call(0.0, 0.0)).WillOnce(Return(0.0));
        expect_sample(right, 0.0, 0.0);
        EXPECT_CALL(mock_metric, call(0.0, 0.0)).WillOnce(Return(0.0));
        expect_weight(2.0);
    }

    EXPECT_EQ(measure(), (residual_t<scalar_t>{}));
}

// both factors are valid, but their product is not
TEST_F(spline_residual_estimator_admission_test_t, rejects_weighted_error_overflow)
{
    auto const large = std::numeric_limits<scalar_t>::max() / 2;
    {
        InSequence sequence;
        expect_measured_samples(large);
        expect_weight(4.0);
    }
    expect_rejection(reason_t::weighted_error_not_finite, midpoint, std::numeric_limits<scalar_t>::infinity());
}

} // namespace
} // namespace crv::spline
