// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "bisector.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::quadrature::construction {
namespace {

constexpr auto initial_tolerance = 7.65; // arbitrary

// --------------------------------------------------------------------------------------------------------------------
// fixtures
// --------------------------------------------------------------------------------------------------------------------

// simple trapezoidal rule that reports a fake internal error
template <std::floating_point t_scalar_t> struct rule_t
{
    using scalar_t = t_scalar_t;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;
    };

    constexpr auto estimate(scalar_t left, scalar_t right, auto const& integrand) const noexcept -> estimate_t
    {
        auto const width = right - left;
        auto const sum = width * (integrand(left) + integrand(right)) / static_cast<scalar_t>(2.0);

        // fake a small internal error; abs() to honor the non-negative contract under reversed bounds
        auto const error = abs(width) * static_cast<scalar_t>(0.1);

        return {sum, error};
    }

    constexpr auto integrate(scalar_t left, scalar_t right, auto const& integrand) const noexcept -> scalar_t
    {
        return estimate(left, right, integrand).sum;
    }

    // samples only the bounds, by design, so any interval with width keeps its samples apart
    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return left != right; }
};

// f(x) = x^2
template <std::floating_point scalar_t> struct quadratic_integrand_t
{
    constexpr auto operator()(scalar_t x) const noexcept -> scalar_t { return x * x; }
};

// f(x) = x^3
template <std::floating_point scalar_t> struct cubic_integrand_t
{
    constexpr auto operator()(scalar_t x) const noexcept -> scalar_t { return x * x * x; }
};

// f(x) = value, stateful
template <std::floating_point scalar_t> struct constant_integrand_t
{
    scalar_t value;
    constexpr auto operator()(scalar_t) const noexcept -> scalar_t { return value; }
};

// f(x) = -x^2
template <std::floating_point scalar_t> struct negative_quadratic_integrand_t
{
    constexpr auto operator()(scalar_t x) const noexcept -> scalar_t { return -(x * x); }
};

template <typename integrand_t, typename rule_t> struct integral_t
{
    using scalar_t = rule_t::scalar_t;
    using estimate_t = sampled_estimate_t<typename rule_t::estimate_t, scalar_t>;

    integrand_t integrand;
    rule_t rule;

    constexpr auto estimate(scalar_t left, scalar_t right) const noexcept -> estimate_t
    {
        return {rule.estimate(left, right, integrand), {}};
    }

    constexpr auto integrate(scalar_t left, scalar_t right) const noexcept -> sampled_area_t<scalar_t>
    {
        return {rule.integrate(left, right, integrand), {}};
    }

    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return rule.resolves(left, right); }
};

template <typename integral_t>
constexpr auto make_parent(integral_t const& integral, typename integral_t::scalar_t left,
    typename integral_t::scalar_t right, typename integral_t::scalar_t tolerance) noexcept
    -> sampled_segment_t<typename integral_t::scalar_t>
{
    return sampled_segment_t<typename integral_t::scalar_t>{
        .left = left,
        .right = right,
        .coarse_integral = integral.integrate(left, right).sum,
        .tolerance = tolerance,
        .depth = 0,
    };
}

constexpr auto sut = bisector_t{};

namespace float64_test_t {

using scalar_t = float64_t;

constexpr auto rule = rule_t<scalar_t>{};
constexpr auto quadratic_integrand = quadratic_integrand_t<scalar_t>{};

// ====================================================================================================================
// even function
// ====================================================================================================================

namespace even_function {

constexpr auto integral = integral_t<quadratic_integrand_t<scalar_t>, rule_t<scalar_t>>{quadratic_integrand, rule};

// trapezoidal of x^2 from 0 to 6: 6 * (0 + 36) / 2 = 108
constexpr auto parent = make_parent(integral, 0.0, 6.0, initial_tolerance);
static_assert(parent.coarse_integral == 108.0);

constexpr auto refinement = sut(integral, parent);

static_assert(refinement.refined_integral == 81.0); // 13.5 + 67.5
static_assert(refinement.children_resolved);

// left child bounds
static_assert(refinement.left.left == 0.0);
static_assert(refinement.left.right == 3.0);
static_assert(refinement.left.tolerance == initial_tolerance * 0.5);
static_assert(refinement.left.depth == 1);

// trapezoidal of x^2 from 0 to 3: 3 * (0 + 9) / 2 = 13.5
static_assert(refinement.left.coarse_integral == 13.5);

// right child bounds
static_assert(refinement.right.left == 3.0);
static_assert(refinement.right.right == 6.0);
static_assert(refinement.right.tolerance == initial_tolerance * 0.5);
static_assert(refinement.right.depth == 1);

// trapezoidal of x^2 from 3 to 6: 3 * (9 + 36) / 2 = 67.5
static_assert(refinement.right.coarse_integral == 67.5);

// error estimate is dominated by subdivision error
// left rule quadrature error: 3.0 * 0.1 = 0.3
// right rule quadrature error: 3.0 * 0.1 = 0.3
// quadrature error sum = 0.6
// subdivision error = abs(81.0 - 108.0) = 27.0
// max error = max(0.6, 27.0) = 27.0
static_assert(refinement.refined_error == 27.0);

// --------------------------------------------------------------------------------------------------------------------
// nested refinement
// --------------------------------------------------------------------------------------------------------------------

// refining a child verifies that depth and tolerance keep propagating past the first level
constexpr auto nested_refinement = sut(integral, refinement.left);

// depth increments off the child, not the root
static_assert(nested_refinement.left.depth == 2);
static_assert(nested_refinement.right.depth == 2);

// tolerance halves again, so 1/4 of the root tolerance
static_assert(nested_refinement.left.tolerance == initial_tolerance * 0.25);
static_assert(nested_refinement.right.tolerance == initial_tolerance * 0.25);

// left child of [0, 3] is [0, 1.5]; right child is [1.5, 3]
static_assert(nested_refinement.left.left == 0.0);
static_assert(nested_refinement.left.right == 1.5);
static_assert(nested_refinement.right.left == 1.5);
static_assert(nested_refinement.right.right == 3.0);

// --------------------------------------------------------------------------------------------------------------------
// reversed bounds
// --------------------------------------------------------------------------------------------------------------------

// parent (6.0 to 0.0), width is -6.0, trapezoidal: -6.0 * (36 + 0) / 2 = -108.0
constexpr auto reversed_parent = make_parent(integral, 6.0, 0.0, initial_tolerance);
static_assert(reversed_parent.coarse_integral == -108.0);

constexpr auto reversed_refinement = sut(integral, reversed_parent);

// left child (6.0 to 3.0), width is -3.0, trapezoidal: -3.0 * (36 + 9) / 2 = -67.5
static_assert(reversed_refinement.left.left == 6.0);
static_assert(reversed_refinement.left.right == 3.0);
static_assert(reversed_refinement.left.tolerance == initial_tolerance * 0.5);
static_assert(reversed_refinement.left.depth == 1);
static_assert(reversed_refinement.left.coarse_integral == -67.5);

// right child (3.0 to 0.0), width is -3.0. trapezoidal: -3.0 * (9 + 0) / 2 = -13.5
static_assert(reversed_refinement.right.left == 3.0);
static_assert(reversed_refinement.right.right == 0.0);
static_assert(reversed_refinement.right.tolerance == initial_tolerance * 0.5);
static_assert(reversed_refinement.right.depth == 1);
static_assert(reversed_refinement.right.coarse_integral == -13.5);

// combined integral is negative
static_assert(reversed_refinement.refined_integral == -81.0);

// error estimate is still positive
static_assert(reversed_refinement.refined_error == 27.0);

} // namespace even_function

// ====================================================================================================================
// odd function, symmetric cancellation
// ====================================================================================================================

namespace odd_function {

using integrand_t = cubic_integrand_t<scalar_t>;
constexpr auto integrand = integrand_t{};
constexpr auto integral = integral_t<integrand_t, rule_t<scalar_t>>{integrand, rule};

// width is 4.0, trapezoidal: 4.0 * (-8 + 8) / 2 = 0.0
constexpr auto parent = make_parent(integral, -2.0, 2.0, initial_tolerance);
static_assert(parent.coarse_integral == 0.0);

constexpr auto refinement = sut(integral, parent);

// left child (-2.0 to 0.0), width is 2.0, trapezoidal: 2.0 * (-8 + 0) / 2 = -8.0
static_assert(refinement.left.coarse_integral == -8.0);

// right child (0.0 to 2.0), width is 2.0, trapezoidal: 2.0 * (0 + 8) / 2 = 8.0
static_assert(refinement.right.coarse_integral == 8.0);

// combined should perfectly cancel back out to 0.0
static_assert(refinement.refined_integral == 0.0);

} // namespace odd_function

// ====================================================================================================================
// constant function
// subdivision error is exactly zero, so quadrature error wins by default
// incidentally exercises stateful integrand storage: constant_integrand_t holds its return value as a member
// ====================================================================================================================

namespace const_function {

using integrand_t = constant_integrand_t<scalar_t>;
constexpr auto integrand = integrand_t{10.0};
constexpr auto integral = integral_t<integrand_t, rule_t<scalar_t>>{integrand, rule};

// parent integral: 4.0 * 10.0 = 40.0
constexpr auto parent = make_parent(integral, 0.0, 4.0, initial_tolerance);
static_assert(parent.coarse_integral == 40.0);

constexpr auto refinement = sut(integral, parent);

// combined integral matches parent, meaning subdivision_error is 0.0
static_assert(refinement.refined_integral == 40.0);

// error estimate is dominated by quadrature error
// left rule error: 2.0 * 0.1 = 0.2
// right rule error: 2.0 * 0.1 = 0.2
// quadrature error sum = 0.4
// subdivision error = abs(40.0 - 40.0) = 0.0
// max error = max(0.4, 0.0) = 0.4
static_assert(refinement.refined_error == 0.4);

} // namespace const_function

// ====================================================================================================================
// quadrature error wins with both components positive
// the const_function namespace tests the degenerate case where subdivision_error is 0; this verifies the max() picks
// the larger of two strictly positive values
// ====================================================================================================================

namespace quadrature_dominant {

// reuse the quadratic integrand on a narrow interval, so subdivision error shrinks below quadrature error
constexpr auto integral = integral_t<quadratic_integrand_t<scalar_t>, rule_t<scalar_t>>{quadratic_integrand, rule};

// parent: 0.5 * (0 + 0.25) / 2 = 0.0625
constexpr auto parent = make_parent(integral, 0.0, 0.5, initial_tolerance);
static_assert(parent.coarse_integral == 0.0625);

constexpr auto refinement = sut(integral, parent);

// left  [0, 0.25]:   0.25 * (0       + 0.0625) / 2 = 0.0078125
// right [0.25, 0.5]: 0.25 * (0.0625  + 0.25)   / 2 = 0.0390625
// sum                                              = 0.046875
static_assert(refinement.refined_integral == 0.046875);

// quadrature error sum: 2 * (0.25 * 0.1)            = 0.05
// subdivision error:    abs(0.046875 - 0.0625)      = 0.015625
// max(0.05, 0.015625) = 0.05
// both positive, quadrature wins
static_assert(refinement.refined_error == 0.05);

} // namespace quadrature_dominant

// ====================================================================================================================
// negative function, negative area
// ====================================================================================================================

namespace negative_function {

using integrand_t = negative_quadratic_integrand_t<scalar_t>;
constexpr auto integrand = integrand_t{};
constexpr auto integral = integral_t<integrand_t, rule_t<scalar_t>>{integrand, rule};

// width is 6.0, trapezoidal: 6.0 * (0 - 36) / 2 = -108.0
constexpr auto parent = make_parent(integral, 0.0, 6.0, initial_tolerance);
static_assert(parent.coarse_integral == -108.0);

constexpr auto refinement = sut(integral, parent);

// left  [0, 3]: 3.0 * (0 + -9)   / 2 = -13.5
// right [3, 6]: 3.0 * (-9 + -36) / 2 = -67.5
static_assert(refinement.left.coarse_integral == -13.5);
static_assert(refinement.right.coarse_integral == -67.5);
static_assert(refinement.refined_integral == -81.0);

// subdivision error = abs(-81.0 - (-108.0)) = 27.0
// max error = max(0.6, 27.0) = 27.0
static_assert(refinement.refined_error == 27.0);

} // namespace negative_function
} // namespace float64_test_t

// ====================================================================================================================
// float32
// this must compile without narrowing or conversion warnings
// ====================================================================================================================

namespace float32_test {

using scalar_t = float32_t;
constexpr auto rule = rule_t<scalar_t>{};

using integrand_t = quadratic_integrand_t<scalar_t>;
constexpr auto integrand = integrand_t{};
constexpr auto integral = integral_t<integrand_t, rule_t<scalar_t>>{integrand, rule};

constexpr auto parent = make_parent(integral, 0.0f, 6.0f, 1.0f);
constexpr auto refinement = sut(integral, parent);

static_assert(refinement.refined_integral == 81.0f);

} // namespace float32_test

struct quadrature_bisector_exception_test_t : Test
{
    using scalar_t = float_t;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;
    };

    using sampled_estimate_t = construction::sampled_estimate_t<estimate_t, scalar_t>;

    struct mock_integral_t
    {
        virtual ~mock_integral_t() = default;
        MOCK_METHOD(sampled_estimate_t, estimate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(sampled_area_t<scalar_t>, integrate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
    };
    StrictMock<mock_integral_t> mock_integral;

    struct integral_t
    {
        using estimate_t = quadrature_bisector_exception_test_t::sampled_estimate_t;
        mock_integral_t* mock;

        auto estimate(scalar_t left, scalar_t right) const -> estimate_t { return mock->estimate(left, right); }
        auto integrate(scalar_t left, scalar_t right) const -> sampled_area_t<scalar_t>
        {
            return mock->integrate(left, right);
        }
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
    };

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{83};
    sampled_segment_t<scalar_t> const parent{
        .left = 0.0, .right = 6.0, .coarse_integral = 18.0, .tolerance = 0.5, .depth = 0};
    bisector_t sut;
    integral_t integral{&mock_integral};

    // classifies a resolved parent and each of its children
    auto expect_geometry(
        sampled_segment_t<scalar_t> const& segment, scalar_t midpoint, bool left_resolved, bool right_resolved) -> void
    {
        EXPECT_CALL(mock_integral, resolves(segment.left, segment.right)).WillOnce(Return(true));
        EXPECT_CALL(mock_integral, resolves(segment.left, midpoint)).WillOnce(Return(left_resolved));
        EXPECT_CALL(mock_integral, resolves(midpoint, segment.right)).WillOnce(Return(right_resolved));
    }

    auto expect_resolved() -> void { expect_geometry(parent, 3.0, true, true); }
};

TEST_F(quadrature_bisector_exception_test_t, retains_each_childs_primary_samples)
{
    using sample_t = construction::sample_t<scalar_t>;
    expect_resolved();
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0))
        .WillOnce(Return(sampled_estimate_t{{6.0, 0.25}, {sample_t{1.5, 2.0}}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0))
        .WillOnce(Return(sampled_estimate_t{{12.0, 0.5}, {sample_t{4.5, 4.0}}}));

    auto const refinement = sut(integral, parent);

    EXPECT_THAT(refinement.left.samples, ElementsAre(sample_t{1.5, 2.0}));
    EXPECT_THAT(refinement.right.samples, ElementsAre(sample_t{4.5, 4.0}));
}

TEST_F(quadrature_bisector_exception_test_t, left_estimate_exception_stops_before_right)
{
    expect_resolved();
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(integral, parent); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_bisector_exception_test_t, right_estimate_exception_after_left)
{
    expect_resolved();
    InSequence sequence;
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{estimate_t{4.5, 0.0}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut(integral, parent); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

// --------------------------------------------------------------------------------------------------------------------
// interior midpoint
// --------------------------------------------------------------------------------------------------------------------

struct unsplittable_parent_case_t
{
    char const* name;
    float_t left;
    float_t right;
    float_t midpoint;
};

struct quadrature_bisector_unsplittable_test_t : quadrature_bisector_exception_test_t,
                                                 WithParamInterface<unsplittable_parent_case_t>
{};

// the strict integral also proves that the geometry is not classified and neither child is estimated
TEST_P(quadrature_bisector_unsplittable_test_t, reports_parent_before_estimating)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const& param = GetParam();
    ASSERT_EQ(std::midpoint(param.left, param.right), param.midpoint);
    auto segment = parent;
    segment.left = param.left;
    segment.right = param.right;

    EXPECT_THAT([&] { sut(integral, segment); },
        throws_diagnostic<error_t>(error_t{
            .reason = adaptive_error_reason_t::no_interior_midpoint, .left = param.left, .right = param.right}));
}

// rounding to even picks a different bound for each neighbor of 3
unsplittable_parent_case_t const unsplittable_parent_cases[] = {
    {"midpoint_at_left", 3.0, 0x1.8000000000001p1, 3.0},
    {"midpoint_at_right", 0x1.7ffffffffffffp1, 3.0, 3.0},
    {"reversed", 0x1.8000000000001p1, 3.0, 3.0},
    {"zero_width", 5.0, 5.0, 5.0},
};
INSTANTIATE_TEST_SUITE_P(parents, quadrature_bisector_unsplittable_test_t, ValuesIn(unsplittable_parent_cases),
    test_name_generator_t<unsplittable_parent_case_t>{});

// the real rule would not resolve this parent; the substituted classification isolates the midpoint check
TEST_F(quadrature_bisector_exception_test_t, splits_parent_with_one_interior_scalar)
{
    auto segment = parent;
    segment.left = 0x1.7ffffffffffffp1;
    segment.right = 0x1.8000000000001p1;
    expect_geometry(segment, 3.0, true, true);
    EXPECT_CALL(mock_integral, estimate(segment.left, 3.0))
        .WillOnce(Return(sampled_estimate_t{estimate_t{1.0, 0.0}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, segment.right))
        .WillOnce(Return(sampled_estimate_t{estimate_t{1.0, 0.0}, {}}));

    EXPECT_EQ(sut(integral, segment).left.right, 3.0);
}

// --------------------------------------------------------------------------------------------------------------------
// parent geometry
// --------------------------------------------------------------------------------------------------------------------

// the strict integral also proves that neither child is classified or estimated
TEST_F(quadrature_bisector_exception_test_t, unresolved_parent_is_reported_before_children)
{
    using error_t = adaptive_error_t<scalar_t>;
    EXPECT_CALL(mock_integral, resolves(0.0, 6.0)).WillOnce(Return(false));

    EXPECT_THAT([&] { sut(integral, parent); },
        throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::unresolved_parent_geometry, .left = 0.0, .right = 6.0}));
}

TEST_F(quadrature_bisector_exception_test_t, parent_geometry_precedes_child_estimates)
{
    auto left_sequence = Sequence{};
    auto right_sequence = Sequence{};
    EXPECT_CALL(mock_integral, resolves(0.0, 6.0)).InSequence(left_sequence, right_sequence).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, resolves(0.0, 3.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, resolves(3.0, 6.0)).WillOnce(Return(true));
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0))
        .InSequence(left_sequence)
        .WillOnce(Return(sampled_estimate_t{estimate_t{1.0, 0.0}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0))
        .InSequence(right_sequence)
        .WillOnce(Return(sampled_estimate_t{estimate_t{1.0, 0.0}, {}}));

    static_cast<void>(sut(integral, parent));
}

// --------------------------------------------------------------------------------------------------------------------
// child geometry
// --------------------------------------------------------------------------------------------------------------------

struct child_geometry_case_t
{
    char const* name;
    bool left_resolved;
    bool right_resolved;
    bool children_resolved;
};

// Both children are estimated whatever their geometry. The refined area is their sum, and the refined error is the
// larger of their summed embedded errors, 0.75, and their discrepancy from the parent's coarse area, |9 - 18|.
struct quadrature_bisector_child_geometry_test_t : quadrature_bisector_exception_test_t,
                                                   WithParamInterface<child_geometry_case_t>
{
    static auto child(scalar_t left, scalar_t right, scalar_t coarse_integral) -> sampled_segment_t<scalar_t>
    {
        return {.left = left, .right = right, .coarse_integral = coarse_integral, .tolerance = 0.25, .depth = 1};
    }
};

TEST_P(quadrature_bisector_child_geometry_test_t, estimates_both_children_and_records_their_geometry)
{
    auto const& param = GetParam();
    expect_geometry(parent, 3.0, param.left_resolved, param.right_resolved);
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{estimate_t{4.0, 0.25}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Return(sampled_estimate_t{estimate_t{5.0, 0.5}, {}}));

    EXPECT_EQ(sut(integral, parent),
        (sampled_refinement_t<scalar_t>{
            .left = child(0.0, 3.0, 4.0),
            .right = child(3.0, 6.0, 5.0),
            .refined_integral = 9.0,
            .refined_error = 9.0,
            .children_resolved = param.children_resolved,
        }));
}

child_geometry_case_t const child_geometry_cases[] = {
    {"both_resolved", true, true, true},
    {"left_unresolved", false, true, false},
    {"right_unresolved", true, false, false},
    {"both_unresolved", false, false, false},
};
INSTANTIATE_TEST_SUITE_P(children, quadrature_bisector_child_geometry_test_t, ValuesIn(child_geometry_cases),
    test_name_generator_t<child_geometry_case_t>{});

// with no discrepancy from the parent, the unresolved children's embedded errors remain
TEST_F(quadrature_bisector_exception_test_t, unresolved_children_keep_embedded_error)
{
    expect_geometry(parent, 3.0, false, false);
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{estimate_t{8.0, 0.25}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Return(sampled_estimate_t{estimate_t{10.0, 0.5}, {}}));

    EXPECT_EQ(sut(integral, parent).refined_error, 0.75);
}

TEST_F(quadrature_bisector_exception_test_t, unresolved_child_still_rejects_invalid_estimate)
{
    using error_t = adaptive_error_t<scalar_t>;
    expect_geometry(parent, 3.0, false, false);
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0))
        .WillOnce(Return(sampled_estimate_t{estimate_t{std::numeric_limits<scalar_t>::quiet_NaN(), 0.0}, {}}));

    EXPECT_THAT([&] { sut(integral, parent); },
        throws_diagnostic<error_t>(
            error_t{.reason = adaptive_error_reason_t::child_area_not_finite, .left = 0.0, .right = 3.0}));
}

TEST_F(quadrature_bisector_exception_test_t, unresolved_child_still_propagates_exception)
{
    expect_geometry(parent, 3.0, true, false);
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{estimate_t{4.5, 0.0}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Throw(failure));

    EXPECT_THAT([&] { sut(integral, parent); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

// --------------------------------------------------------------------------------------------------------------------
// child estimates
// --------------------------------------------------------------------------------------------------------------------

using limits_t = std::numeric_limits<float_t>;
constexpr auto nan_value = limits_t::quiet_NaN();
constexpr auto inf_value = limits_t::infinity();
constexpr auto max_value = limits_t::max();

struct invalid_child_case_t
{
    char const* name;
    float_t area;
    float_t error;
    adaptive_error_reason_t reason;
};

struct quadrature_bisector_invalid_child_test_t : quadrature_bisector_exception_test_t,
                                                  WithParamInterface<invalid_child_case_t>
{
    using error_t = adaptive_error_t<scalar_t>;

    estimate_t const invalid{GetParam().area, GetParam().error};

    static auto failure(scalar_t left, scalar_t right) -> error_t
    {
        return {.reason = GetParam().reason, .left = left, .right = right};
    }
};

TEST_P(quadrature_bisector_invalid_child_test_t, invalid_left_child_stops_before_right)
{
    expect_resolved();
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{invalid, {}}));
    EXPECT_THAT([&] { sut(integral, parent); }, throws_diagnostic<error_t>(failure(0.0, 3.0)));
}

TEST_P(quadrature_bisector_invalid_child_test_t, invalid_right_child_is_reported_over_its_own_bounds)
{
    expect_resolved();
    EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{estimate_t{4.5, 0.0}, {}}));
    EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Return(sampled_estimate_t{invalid, {}}));
    EXPECT_THAT([&] { sut(integral, parent); }, throws_diagnostic<error_t>(failure(3.0, 6.0)));
}

invalid_child_case_t const invalid_child_cases[] = {
    {"nan_area", nan_value, 0.0, adaptive_error_reason_t::child_area_not_finite},
    {"positive_infinite_area", inf_value, 0.0, adaptive_error_reason_t::child_area_not_finite},
    {"negative_infinite_area", -inf_value, 0.0, adaptive_error_reason_t::child_area_not_finite},
    {"nan_error", 1.0, nan_value, adaptive_error_reason_t::child_error_not_finite},
    {"positive_infinite_error", 1.0, inf_value, adaptive_error_reason_t::child_error_not_finite},
    {"negative_infinite_error", 1.0, -inf_value, adaptive_error_reason_t::child_error_not_finite},
    {"negative_error", 1.0, -limits_t::denorm_min(), adaptive_error_reason_t::child_error_negative},
};
INSTANTIATE_TEST_SUITE_P(children, quadrature_bisector_invalid_child_test_t, ValuesIn(invalid_child_cases),
    test_name_generator_t<invalid_child_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// combined estimates
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_bisector_combination_test_t : quadrature_bisector_exception_test_t
{
    auto refine(scalar_t coarse_area, estimate_t left, estimate_t right) -> sampled_refinement_t<scalar_t>
    {
        expect_resolved();
        EXPECT_CALL(mock_integral, estimate(0.0, 3.0)).WillOnce(Return(sampled_estimate_t{left, {}}));
        EXPECT_CALL(mock_integral, estimate(3.0, 6.0)).WillOnce(Return(sampled_estimate_t{right, {}}));
        auto segment = parent;
        segment.coarse_integral = coarse_area;
        return sut(integral, segment);
    }
};

// every operand here is finite, and each case overflows exactly one operation
struct combination_overflow_case_t
{
    char const* name;
    float_t coarse_area;
    float_t left_area;
    float_t left_error;
    float_t right_area;
    float_t right_error;
    adaptive_error_reason_t reason;
};

struct quadrature_bisector_combination_overflow_test_t : quadrature_bisector_combination_test_t,
                                                         WithParamInterface<combination_overflow_case_t>
{};

TEST_P(quadrature_bisector_combination_overflow_test_t, reports_operation_over_parent)
{
    using error_t = adaptive_error_t<scalar_t>;
    auto const& param = GetParam();
    EXPECT_THAT(
        [&] { refine(param.coarse_area, {param.left_area, param.left_error}, {param.right_area, param.right_error}); },
        throws_diagnostic<error_t>(error_t{.reason = param.reason, .left = 0.0, .right = 6.0}));
}

combination_overflow_case_t const combination_overflow_cases[] = {
    {"positive_area_sum", 0.0, 0.75 * max_value, 0.0, 0.75 * max_value, 0.0,
        adaptive_error_reason_t::area_sum_not_finite},
    {"negative_area_sum", 0.0, -0.75 * max_value, 0.0, -0.75 * max_value, 0.0,
        adaptive_error_reason_t::area_sum_not_finite},
    {"error_sum", 0.0, 1.0, 0.75 * max_value, -1.0, 0.75 * max_value, adaptive_error_reason_t::error_sum_not_finite},
    {"positive_area_difference", -0.75 * max_value, 0.75 * max_value, 0.0, 0.0, 0.0,
        adaptive_error_reason_t::area_difference_not_finite},
    {"negative_area_difference", 0.75 * max_value, -0.75 * max_value, 0.0, 0.0, 0.0,
        adaptive_error_reason_t::area_difference_not_finite},
};
INSTANTIATE_TEST_SUITE_P(overflows, quadrature_bisector_combination_overflow_test_t,
    ValuesIn(combination_overflow_cases), test_name_generator_t<combination_overflow_case_t>{});

TEST_F(quadrature_bisector_combination_test_t, accepts_largest_finite_combination)
{
    auto const refinement = refine(0.0, {0.5 * max_value, 0.5 * max_value}, {0.5 * max_value, 0.5 * max_value});
    EXPECT_EQ(refinement.refined_integral, max_value);
    EXPECT_EQ(refinement.refined_error, max_value);
}

TEST_F(quadrature_bisector_combination_test_t, canceling_children_may_have_zero_area_and_error)
{
    auto const refinement = refine(0.0, {-4.0, 0.0}, {4.0, 0.0});
    EXPECT_EQ(refinement.refined_integral, 0.0);
    EXPECT_EQ(refinement.refined_error, 0.0);
}

TEST_F(quadrature_bisector_combination_test_t, child_tolerance_may_round_to_zero)
{
    auto segment = parent;
    segment.tolerance = limits_t::denorm_min();
    expect_resolved();
    EXPECT_CALL(mock_integral, estimate).Times(2).WillRepeatedly(Return(sampled_estimate_t{estimate_t{1.0, 0.0}, {}}));

    EXPECT_EQ(sut(integral, segment).left.tolerance, 0.0);
}

} // namespace
} // namespace crv::quadrature::construction
