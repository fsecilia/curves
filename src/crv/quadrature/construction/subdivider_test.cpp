// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdivider.hpp"
#include <crv/quadrature/construction/monotone_refinement_policy.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace crv::quadrature::construction {
namespace {

using scalar_t = float_t;
using segment_t = construction::sampled_segment_t<scalar_t>;
using refinement_t = construction::sampled_refinement_t<scalar_t>;

using stack_t = std::vector<segment_t>;

struct stub_integral_t
{
    using estimate_t = sampled_estimate_t<scalar_t, scalar_t>;
    auto estimate(scalar_t, scalar_t) const noexcept -> estimate_t;
    auto integrate(scalar_t, scalar_t) const noexcept -> sampled_area_t<scalar_t>;
    auto resolves(scalar_t, scalar_t) const noexcept -> bool;
};

// ====================================================================================================================
// refinement_predicate_t
// ====================================================================================================================

namespace refinement_predicate_test {

using sut_t = refinement_predicate_t<scalar_t>;
constexpr auto sut = sut_t{};

// --------------------------------------------------------------------------------------------------------------------
// baseline
//
// comfortably inside every limit, so refinement continues
// --------------------------------------------------------------------------------------------------------------------

constexpr auto base_limit = 10;
constexpr auto resolved = true; // both children can serve as baselines
constexpr auto base_area = 1.0;
constexpr auto base_error = 100.0; // huge error demands refinement
constexpr auto base_min_width = sut_t::min_width;
constexpr auto base_noise = base_area * sut_t::relative_noise_margin;

constexpr auto base_segment = segment_t{
    .left = 0.0,
    .right = base_min_width * 10.0, // plenty of width
    .coarse_integral = 0.0,
    .tolerance = base_noise * 2.0, // segment tolerance dominates noise floor
    .depth = 5, // safely below limit
};

// baseline always passes
static_assert(sut(base_segment, base_area, base_error, base_limit, resolved));

// --------------------------------------------------------------------------------------------------------------------
// isolated stops
//
// change one baseline condition at a time; each case should stop refinement
// --------------------------------------------------------------------------------------------------------------------

// depth dominates
static_assert(!sut(base_segment, base_area, base_error, 5, resolved));
static_assert(sut(base_segment, base_area, base_error, 5, resolved).refinement_limited);

// width dominates
constexpr auto narrow_segment = [] {
    auto segment = base_segment;
    segment.right = segment.left + (base_min_width / 2.0);
    return segment;
}();
static_assert(!sut(narrow_segment, base_area, base_error, base_limit, resolved));
static_assert(sut(narrow_segment, base_area, base_error, base_limit, resolved).refinement_limited);

// error dominates, falling below tolerance, but above noise floor
//
// base_segment.tolerance is base_noise * 2.0. Set error right between them.
constexpr auto low_error = base_noise * 1.5;
static_assert(!sut(base_segment, base_area, low_error, base_limit, resolved));
static_assert(!sut(base_segment, base_area, low_error, base_limit, resolved).refinement_limited);

// noise floor dominates, becoming the ceiling
constexpr auto low_tolerance_segment = [] {
    auto segment = base_segment;
    segment.tolerance = base_noise / 2.0; // error is now lower than noise floor
    return segment;
}();

// error is higher than tolerance, but lower than noise floor
constexpr auto noise_dominated_error = base_noise * 0.75;
static_assert(!sut(low_tolerance_segment, base_area, noise_dominated_error, base_limit, resolved));

// --------------------------------------------------------------------------------------------------------------------
// edge and boundary cases
// --------------------------------------------------------------------------------------------------------------------

// tolerance tie; segment.tolerance == noise_floor
constexpr auto tie_segment = [] {
    auto segment = base_segment;
    segment.tolerance = base_noise;
    return segment;
}();

// error slightly above tie requires refinement
static_assert(sut(tie_segment, base_area, base_noise + 0.1, base_limit, resolved));

// error exactly equal to tie must halt refinement
static_assert(!sut(tie_segment, base_area, base_noise, base_limit, resolved));

// zero area; noise floor is zero, so segment tolerance wins
constexpr auto zero_area_segment = [] {
    auto segment = base_segment;
    segment.tolerance = 1.0;
    return segment;
}();
static_assert(sut(zero_area_segment, 0.0, 2.0, base_limit, resolved));
static_assert(!sut(zero_area_segment, 0.0, 0.5, base_limit, resolved));

// negative area still uses positive noise floor through abs(area)
constexpr auto negative_area = -base_area;
static_assert(!sut(base_segment, negative_area, low_error, base_limit, resolved));

// inverted segment has negative width and must stop refinement
constexpr auto inverted_segment = [] {
    auto s = base_segment;
    s.left = 100.0;
    s.right = 0.0; // width is now -100.0
    return s;
}();
static_assert(!sut(inverted_segment, base_area, base_error, base_limit, resolved));

// negative error is below any valid positive tolerance
static_assert(!sut(base_segment, base_area, -1.0, base_limit, resolved));

// a tolerance that rounded to zero leaves only the noise floor, which still accepts equality
constexpr auto zero_tolerance_segment = [] {
    auto segment = base_segment;
    segment.tolerance = 0.0;
    return segment;
}();
static_assert(!sut(zero_tolerance_segment, base_area, base_noise, base_limit, resolved));
static_assert(sut(zero_tolerance_segment, base_area, base_noise * 2.0, base_limit, resolved));

// with no tolerance and no noise floor, only a zero error converges
static_assert(!sut(zero_tolerance_segment, 0.0, 0.0, base_limit, resolved));
static_assert(sut(zero_tolerance_segment, 0.0, std::numeric_limits<scalar_t>::denorm_min(), base_limit, resolved));

// the noise floor of the smallest area rounds to zero
static_assert(sut(zero_tolerance_segment, std::numeric_limits<scalar_t>::denorm_min(),
    std::numeric_limits<scalar_t>::denorm_min(), base_limit, resolved));

// the noise floor of the largest area stays finite, so it cannot accept every error
static_assert(sut(zero_tolerance_segment, std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::max(),
    base_limit, resolved));

// --------------------------------------------------------------------------------------------------------------------
// child geometry
//
// unresolved children cannot serve as baselines, which stops refinement as a structural limit unless already converged
// --------------------------------------------------------------------------------------------------------------------

constexpr auto unresolved = false;

static_assert(!sut(base_segment, base_area, base_error, base_limit, unresolved));
static_assert(sut(base_segment, base_area, base_error, base_limit, unresolved).refinement_limited);

// a refined error within tolerance converges normally
static_assert(!sut(base_segment, base_area, low_error, base_limit, unresolved));
static_assert(!sut(base_segment, base_area, low_error, base_limit, unresolved).refinement_limited);

// so does one within the noise floor
static_assert(!sut(low_tolerance_segment, base_area, noise_dominated_error, base_limit, unresolved).refinement_limited);

// a valid zero tolerance still converges on a zero error
static_assert(!sut(zero_tolerance_segment, 0.0, 0.0, base_limit, unresolved).refinement_limited);

// the limit coincides with the other structural limits without changing them
static_assert(sut(base_segment, base_area, base_error, 5, unresolved).refinement_limited);
static_assert(sut(narrow_segment, base_area, base_error, base_limit, unresolved).refinement_limited);

// --------------------------------------------------------------------------------------------------------------------
// supplied allowance and limits
// --------------------------------------------------------------------------------------------------------------------

using limits_t = refinement_limits_t<scalar_t>;
constexpr auto base_limits = limits_t{.depth = base_limit, .min_width = base_min_width};

// a supplied allowance replaces both the segment's tolerance and noise relative to its area, and accepts equality
static_assert(!sut.decide(base_segment, base_error, base_error, base_limits, resolved, false));
static_assert(!sut.decide(base_segment, base_error, base_error, base_limits, resolved, false).refinement_limited);
static_assert(sut.decide(base_segment, base_error, base_error * 2.0, base_limits, resolved, false));
static_assert(sut.decide(base_segment, 0.0, base_segment.tolerance, base_limits, resolved, false));

// supplied limits replace the ordinary ones
static_assert(sut.decide(base_segment, 0.0, base_error, {5, base_min_width}, resolved, false).refinement_limited);
static_assert(sut.decide(base_segment, 0.0, base_error, {6, base_min_width}, resolved, false).refine);
static_assert(sut.decide(narrow_segment, 0.0, base_error, {base_limit, 0.0}, resolved, false).refine);
static_assert(sut.decide(narrow_segment, 0.0, base_error, {base_limit, 0.0}, unresolved, false).refinement_limited);

// Audits can request subdivision even when the quadrature error is allowed, but cannot waive any limit.
static_assert(sut.decide(base_segment, base_error, 0.0, base_limits, resolved, true).refine);
static_assert(sut.decide(base_segment, base_error, 0.0, {5, base_min_width}, resolved, true).refinement_limited);
static_assert(sut.decide(narrow_segment, base_error, 0.0, base_limits, resolved, true).refinement_limited);
static_assert(sut.decide(base_segment, base_error, 0.0, base_limits, unresolved, true).refinement_limited);
static_assert(!sut.decide(base_segment, base_error, 0.0, {5, base_min_width}, resolved, true).refine);

} // namespace refinement_predicate_test

// ====================================================================================================================
// subdivider_t
// ====================================================================================================================

namespace subdivider_test {

// accumulates final results
struct builder_t
{
    int_t appended_segment_count = 0;
    scalar_t total_integral = 0.0;
    bool was_refinement_limited = false;

    constexpr auto append(scalar_t, scalar_t integral, scalar_t, bool refinement_limited) -> void
    {
        ++appended_segment_count;
        total_integral += integral;
        was_refinement_limited |= refinement_limited;
    }
};

// bisector that just increments depth and divides the integral
struct stub_bisector_t
{
    constexpr auto operator()(stub_integral_t const&, segment_t const& seg) const -> refinement_t
    {
        return refinement_t
        {
            .left = segment_t
            {
                .left = 0.0,
                .right = seg.right/2.0,
                .coarse_integral = seg.coarse_integral / 2.0,
                .tolerance = 0.0,
                .depth = seg.depth + 1,
            },
            .right = segment_t
            {
                .left = seg.right/2.0,
                .right = seg.right,
                .coarse_integral = seg.coarse_integral / 2.0,
                .tolerance = 0.0,
                .depth = seg.depth + 1,
            },
            .refined_integral = seg.coarse_integral,
            .refined_error = 0.0,
            .children_resolved = true,
        };
    }
};

// predicate that strictly stops at a given depth
struct stub_predicate_t
{
    using scalar_t = float_t;

    int_t depth;

    constexpr auto operator()(stub_integral_t const&, segment_t const& seg, refinement_t const&, int_t) const noexcept
        -> refinement_decision_t
    {
        return {.refine = seg.depth < depth, .refinement_limited = false};
    }
};

constexpr auto test_immediate_termination() -> bool
{
    auto stack = stack_t{};
    auto builder = builder_t{};
    auto const initial_segment
        = segment_t{.left = 0.0, .right = 0.0, .coarse_integral = 100.0, .tolerance = 0.0, .depth = 0};

    stack.push_back(initial_segment);

    // predicate stops immediately at depth 0
    auto const sut = subdivider_t<segment_t, stub_predicate_t, stub_bisector_t>{
        .should_refine = stub_predicate_t{.depth = 0},
        .bisect = stub_bisector_t{},
    };

    sut.run(stack, stub_integral_t{}, builder, 10);

    // halts immediately, refines once, fails the predicate, and appends
    return builder.appended_segment_count == 1 && builder.total_integral == 100.0;
}
static_assert(test_immediate_termination());

constexpr auto test_shallow_subdivision() -> bool
{
    auto stack = stack_t{};
    auto builder = builder_t{};
    auto const initial_segment
        = segment_t{.left = 0.0, .right = 0.0, .coarse_integral = 100.0, .tolerance = 0.0, .depth = 0};

    stack.push_back(initial_segment);

    // predicate allows exactly one level of refinement
    auto const sut = subdivider_t<segment_t, stub_predicate_t, stub_bisector_t>{
        .should_refine = stub_predicate_t{.depth = 1},
        .bisect = stub_bisector_t{},
    };

    sut.run(stack, stub_integral_t{}, builder, 10);

    // splits root into 2 segments, which then fail the predicate and append
    return builder.appended_segment_count == 2 && builder.total_integral == 100.0;
}
static_assert(test_shallow_subdivision());

constexpr auto test_structural_limit_is_forwarded_to_builder() -> bool
{
    struct always_limited_predicate_t
    {
        constexpr auto operator()(stub_integral_t const&, segment_t const&, refinement_t const&, int_t) const noexcept
            -> refinement_decision_t
        {
            return {.refine = false, .refinement_limited = true};
        }
    };

    auto stack = stack_t{};
    auto builder = builder_t{};
    stack.push_back(segment_t{.left = 0.0, .right = 1.0, .coarse_integral = 1.0, .tolerance = 0.0, .depth = 0});

    auto const sut = subdivider_t<segment_t, always_limited_predicate_t, stub_bisector_t>{};
    sut.run(stack, stub_integral_t{}, builder, 10);

    return builder.appended_segment_count == 1 && builder.was_refinement_limited;
}
static_assert(test_structural_limit_is_forwarded_to_builder());

} // namespace subdivider_test

// ====================================================================================================================
// subdivider_t refine call-count contract
// ====================================================================================================================

namespace subdivider_bisector_contract_test {

struct mock_bisector_t
{
    virtual ~mock_bisector_t() = default;

    MOCK_METHOD(refinement_t, call, (segment_t const&), (const));
};

struct bisector_t
{
    mock_bisector_t* mock;

    auto operator()(stub_integral_t const&, segment_t const& seg) const -> refinement_t { return mock->call(seg); }
};

struct builder_t
{
    int_t appended_segment_count = 0;

    auto append(scalar_t, scalar_t, scalar_t, bool) -> void { ++appended_segment_count; }
};

// predicate that strictly stops at a given depth
struct stub_predicate_t
{
    using scalar_t = float_t;

    int_t depth;

    constexpr auto operator()(stub_integral_t const&, segment_t const& seg, refinement_t const&, int_t) const noexcept
        -> refinement_decision_t
    {
        return {.refine = seg.depth < depth, .refinement_limited = false};
    }
};

// returns a depth+1 balanced refinement; integral and error pass through unchanged
auto make_balanced_refinement(segment_t const& seg) -> refinement_t
{
    auto const mid = std::midpoint(seg.left, seg.right);
    return refinement_t{
        .left = segment_t{
            .left = seg.left,
            .right = mid,
            .coarse_integral = seg.coarse_integral / 2.0,
            .tolerance = 0.0,
            .depth = seg.depth + 1,
        },
        .right = segment_t{
            .left = mid,
            .right = seg.right,
            .coarse_integral = seg.coarse_integral / 2.0,
            .tolerance = 0.0,
            .depth = seg.depth + 1,
        },
        .refined_integral = seg.coarse_integral,
        .refined_error = 0.0,
        .children_resolved = true,
    };
}

TEST(quadrature_subdivider_bisector_contract_test, refines_once_per_popped_segment_at_depth_two)
{
    // complete tree through depth 2: 1 + 2 + 4 = 7 refine calls, then four leaves append
    auto stack = stack_t{};
    auto builder = builder_t{};
    stack.push_back(segment_t{.left = 0.0, .right = 4.0, .coarse_integral = 100.0, .tolerance = 0.0, .depth = 0});

    StrictMock<mock_bisector_t> mock_bisector;
    EXPECT_CALL(mock_bisector, call(_)).Times(7).WillRepeatedly(make_balanced_refinement);

    auto const sut = subdivider_t<segment_t, stub_predicate_t, bisector_t>{
        .should_refine = stub_predicate_t{.depth = 2},
        .bisect = bisector_t{&mock_bisector},
    };
    sut.run(stack, stub_integral_t{}, builder, 10);

    EXPECT_EQ(builder.appended_segment_count, 4);
}

TEST(quadrature_subdivider_bisector_contract_test, refines_once_when_predicate_stops_at_root)
{
    auto stack = stack_t{};
    auto builder = builder_t{};
    stack.push_back(segment_t{.left = 0.0, .right = 4.0, .coarse_integral = 100.0, .tolerance = 0.0, .depth = 0});

    StrictMock<mock_bisector_t> mock_bisector;
    EXPECT_CALL(mock_bisector, call(_)).WillOnce(make_balanced_refinement);

    auto const sut = subdivider_t<segment_t, stub_predicate_t, bisector_t>{
        .should_refine = stub_predicate_t{.depth = 0},
        .bisect = bisector_t{&mock_bisector},
    };
    sut.run(stack, stub_integral_t{}, builder, 10);

    EXPECT_EQ(builder.appended_segment_count, 1);
}

} // namespace subdivider_bisector_contract_test

// ====================================================================================================================
// subdivider_t interactions
// ====================================================================================================================

struct quadrature_subdivider_interaction_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };

    struct mock_bisector_t
    {
        virtual ~mock_bisector_t() = default;
        MOCK_METHOD(refinement_t, call, (segment_t const&), (const));
    };
    StrictMock<mock_bisector_t> mock_bisector;

    struct bisector_t
    {
        mock_bisector_t* mock;
        auto operator()(stub_integral_t const&, segment_t const& segment) const -> refinement_t
        {
            return mock->call(segment);
        }
    };

    using limits_t = refinement_limits_t<scalar_t>;
    static constexpr auto min_width = scalar_t{0x1p-20};

    struct mock_predicate_t
    {
        virtual ~mock_predicate_t() = default;
        MOCK_METHOD(refinement_decision_t, call, (segment_t const&, scalar_t, scalar_t, int_t, bool), (const));
        MOCK_METHOD(refinement_decision_t, decide, (segment_t const&, scalar_t, scalar_t, limits_t const&, bool, bool),
            (const));
    };
    StrictMock<mock_predicate_t> mock_predicate;

    struct predicate_t
    {
        using scalar_t = float_t;
        static constexpr auto min_width = quadrature_subdivider_interaction_test_t::min_width;
        mock_predicate_t* mock;
        auto operator()(stub_integral_t const&, segment_t const& parent, refinement_t const& refinement,
            int_t depth) const -> refinement_decision_t
        {
            return mock->call(
                parent, refinement.refined_integral, refinement.refined_error, depth, refinement.children_resolved);
        }
        auto decide(segment_t const& segment, scalar_t allowance, scalar_t error, limits_t const& limits,
            bool children_resolved, bool audit_requests_refinement) const -> refinement_decision_t
        {
            return mock->decide(segment, allowance, error, limits, children_resolved, audit_requests_refinement);
        }
    };

    struct mock_noise_allowance_t
    {
        virtual ~mock_noise_allowance_t() = default;
        MOCK_METHOD(scalar_t, area, (segment_t const&, refinement_t const&), (const));
    };
    StrictMock<mock_noise_allowance_t> mock_noise_allowance;

    struct noise_allowance_t
    {
        mock_noise_allowance_t* mock;
        auto area(segment_t const& parent, refinement_t const& refinement) const -> scalar_t
        {
            return mock->area(parent, refinement);
        }
    };

    struct mock_audit_t
    {
        MOCK_METHOD(bool, call, (segment_t const&, refinement_t const&, scalar_t, origin_allowance_t<scalar_t> const&),
            (const));
    };
    StrictMock<mock_audit_t> mock_audit;

    struct audit_t
    {
        mock_audit_t* mock;
        auto operator()(stub_integral_t const&, segment_t const& segment, refinement_t const& refinement,
            scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> bool
        {
            return mock->call(segment, refinement, mean_tolerance, origin_allowance);
        }
    };

    struct mock_builder_t
    {
        virtual ~mock_builder_t() = default;
        MOCK_METHOD(void, append, (scalar_t, scalar_t, scalar_t, bool));
    };
    StrictMock<mock_builder_t> mock_builder;

    static auto segment(scalar_t left, scalar_t right, int_t depth) -> segment_t
    {
        return {.left = left, .right = right, .coarse_integral = right - left, .tolerance = 0.5, .depth = depth};
    }

    // the area may be negative and the error zero; neither is a reason to stop
    static auto refinement(segment_t const& parent, scalar_t area, scalar_t error, bool children_resolved = true)
        -> refinement_t
    {
        auto const middle = std::midpoint(parent.left, parent.right);
        return {
            .left = segment(parent.left, middle, parent.depth + 1),
            .right = segment(middle, parent.right, parent.depth + 1),
            .refined_integral = area,
            .refined_error = error,
            .children_resolved = children_resolved,
        };
    }

    static constexpr auto depth_limit = int_t{7};
    segment_t const first = segment(0.0, 4.0, 0);
    segment_t const second = segment(4.0, 8.0, 0);
    stack_t stack{second, first};
    subdivider_t<segment_t, predicate_t, bisector_t> const sut{
        .should_refine = predicate_t{&mock_predicate}, .bisect = bisector_t{&mock_bisector}};
    using monotone_policy_t = monotone_refinement_policy_t<predicate_t, noise_allowance_t, audit_t>;
    subdivider_t<segment_t, monotone_policy_t, bisector_t> const monotone_sut{
        .should_refine = monotone_policy_t{.should_refine = predicate_t{&mock_predicate},
            .allow_noise = noise_allowance_t{&mock_noise_allowance},
            .audit_residual = audit_t{&mock_audit}},
        .bisect = bisector_t{&mock_bisector}};

    auto expect_accepted(
        segment_t const& parent, scalar_t area, scalar_t error, bool limited, bool children_resolved = true) -> void
    {
        EXPECT_CALL(mock_bisector, call(parent)).WillOnce(Return(refinement(parent, area, error, children_resolved)));
        EXPECT_CALL(mock_predicate, call(parent, area, error, depth_limit, children_resolved))
            .WillOnce(Return(refinement_decision_t{.refine = false, .refinement_limited = limited}));
        EXPECT_CALL(mock_builder, append(parent.right, area, error, limited));
    }

    // exceeds every segment's tolerance and differs from every area and error in these tests
    static constexpr auto noise_allowance = scalar_t{0.75};
    static constexpr auto mean_tolerance = scalar_t{0.25};
    static constexpr auto ordinary_limits = limits_t{.depth = depth_limit, .min_width = min_width};
    static constexpr auto no_first_query = origin_allowance_t<scalar_t>{};

    // expects one bisection and the rule comparison that precedes any audit
    auto expect_monotone_decision(segment_t const& parent, refinement_t const& refinement,
        refinement_decision_t decision, scalar_t noise = noise_allowance, scalar_t allowance = noise_allowance,
        limits_t limits = ordinary_limits) -> void
    {
        EXPECT_CALL(mock_bisector, call(parent)).WillOnce(Return(refinement));
        EXPECT_CALL(mock_noise_allowance, area(parent, refinement)).WillOnce(Return(noise));
        EXPECT_CALL(mock_predicate,
            decide(parent, allowance, refinement.refined_error, limits, refinement.children_resolved, false))
            .WillOnce(Return(decision));
    }

    // expects a segment that is limited before any audit
    auto expect_monotone_limited(segment_t const& parent, scalar_t area, scalar_t error) -> void
    {
        expect_monotone_decision(
            parent, refinement(parent, area, error), {.refine = false, .refinement_limited = true});
        EXPECT_CALL(mock_builder, append(parent.right, area, error, true));
    }

    auto run_monotone(origin_allowance_t<scalar_t> const& origin_allowance = no_first_query) -> void
    {
        monotone_sut.run(stack, stub_integral_t{}, mock_builder, depth_limit, mean_tolerance, origin_allowance);
    }
};

TEST_F(quadrature_subdivider_interaction_test_t, refines_and_appends_from_left_to_right)
{
    auto const sequence = InSequence{};
    auto split = refinement(first, 4.0, 3.0);
    split.left.samples = {{1.0, 2.0}};
    split.right.samples = {{3.0, 5.0}};
    EXPECT_CALL(mock_bisector, call(first)).WillOnce(Return(split));
    EXPECT_CALL(mock_predicate, call(first, 4.0, 3.0, depth_limit, true))
        .WillOnce(Return(refinement_decision_t{.refine = true, .refinement_limited = false}));
    expect_accepted(split.left, -2.0, 0.0, false);
    expect_accepted(split.right, 0.0, 0.25, true);
    expect_accepted(second, 5.0, 0.125, false);

    sut.run(stack, stub_integral_t{}, mock_builder, depth_limit);
}

// The predicate receives the bisector's child geometry with the refined area and error. A limited decision appends that
// area and error, and the strict mocks prove that neither child is refined.
TEST_F(quadrature_subdivider_interaction_test_t, forwards_unresolved_children_to_predicate_and_appends_limited)
{
    auto const sequence = InSequence{};
    expect_accepted(first, 4.0, 3.0, true, false);
    expect_accepted(second, 5.0, 0.125, false, false);

    sut.run(stack, stub_integral_t{}, mock_builder, depth_limit);
}

// the strict mocks also prove that the failed segment is neither judged nor appended
TEST_F(quadrature_subdivider_interaction_test_t, refinement_failure_propagates_after_earlier_segment)
{
    auto const sequence = InSequence{};
    expect_accepted(first, 4.0, 0.0, false);
    EXPECT_CALL(mock_bisector, call(second)).WillOnce(Throw(exception_t{71}));

    EXPECT_THAT([&] { sut.run(stack, stub_integral_t{}, mock_builder, depth_limit); },
        Throws<exception_t>(Field(&exception_t::code, 71)));
    EXPECT_TRUE(stack.empty());
}

TEST_F(quadrature_subdivider_interaction_test_t, completes_with_exactly_the_permitted_assessments)
{
    auto const sequence = InSequence{};
    expect_accepted(first, 4.0, 0.0, false);
    expect_accepted(second, 5.0, 0.125, false);

    auto limited_sut = sut;
    limited_sut.assessment_limit = 2;
    limited_sut.run(stack, stub_integral_t{}, mock_builder, depth_limit);

    EXPECT_TRUE(stack.empty());
}

// Every segment left is still judged on its own refined estimate. The strict mocks prove that none of them is split.
TEST_F(quadrature_subdivider_interaction_test_t, segments_after_assessment_limit_are_accepted_without_splitting)
{
    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 3.0);
    auto const request_split = refinement_decision_t{.refine = true, .refinement_limited = false};
    EXPECT_CALL(mock_bisector, call(first)).WillOnce(Return(split));
    EXPECT_CALL(mock_predicate, call(first, 4.0, 3.0, depth_limit, true)).WillOnce(Return(request_split));

    // the last permitted assessment has now been used
    EXPECT_CALL(mock_bisector, call(split.left)).WillOnce(Return(refinement(split.left, 2.0, 0.25)));
    EXPECT_CALL(mock_predicate, call(split.left, 2.0, 0.25, depth_limit, true)).WillOnce(Return(request_split));
    EXPECT_CALL(mock_builder, append(split.left.right, 2.0, 0.25, true));
    expect_accepted(split.right, 2.0, 0.125, false);
    expect_accepted(second, 5.0, 0.5, true);

    auto limited_sut = sut;
    limited_sut.assessment_limit = 1;
    limited_sut.run(stack, stub_integral_t{}, mock_builder, depth_limit);

    EXPECT_TRUE(stack.empty());
}

TEST_F(quadrature_subdivider_interaction_test_t, only_audits_otherwise_accepted_segments)
{
    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 3.0);
    auto const first_child = refinement(split.left, 2.0, 0.0);
    expect_monotone_decision(first, split, {.refine = true, .refinement_limited = false});
    expect_monotone_decision(split.left, first_child, {.refine = false, .refinement_limited = false});
    EXPECT_CALL(mock_audit, call(split.left, first_child, mean_tolerance, no_first_query)).WillOnce(Return(false));
    EXPECT_CALL(mock_builder, append(split.left.right, 2.0, 0.0, false));
    expect_monotone_limited(split.right, 2.0, 0.25);
    expect_monotone_limited(second, 5.0, 0.125);

    run_monotone();
}

TEST_F(quadrature_subdivider_interaction_test_t, audit_requests_subdivision_without_changing_area_or_error)
{
    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 0.125);
    expect_monotone_decision(first, split, {.refine = false, .refinement_limited = false});
    EXPECT_CALL(mock_audit, call(first, split, mean_tolerance, no_first_query)).WillOnce(Return(true));
    EXPECT_CALL(mock_predicate, decide(first, noise_allowance, 0.125, ordinary_limits, true, true))
        .WillOnce(Return(refinement_decision_t{.refine = true, .refinement_limited = false}));
    expect_monotone_limited(split.left, 2.0, 0.25);
    expect_monotone_limited(split.right, 2.0, 0.25);
    expect_monotone_limited(second, 5.0, 0.125);

    run_monotone();
}

TEST_F(quadrature_subdivider_interaction_test_t, limited_audit_appends_measured_area_and_error)
{
    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 0.125, false);
    expect_monotone_decision(first, split, {.refine = false, .refinement_limited = false});
    EXPECT_CALL(mock_audit, call(first, split, mean_tolerance, no_first_query)).WillOnce(Return(true));
    EXPECT_CALL(mock_predicate, decide(first, noise_allowance, 0.125, ordinary_limits, false, true))
        .WillOnce(Return(refinement_decision_t{.refine = false, .refinement_limited = true}));
    EXPECT_CALL(mock_builder, append(first.right, 4.0, 0.125, true));
    expect_monotone_limited(second, 5.0, 0.125);

    run_monotone();
}

TEST_F(quadrature_subdivider_interaction_test_t, allows_segment_tolerance_above_noise)
{
    stack = {first};
    auto const sequence = InSequence{};
    expect_monotone_decision(
        first, refinement(first, 4.0, 3.0), {.refine = false, .refinement_limited = true}, 0.25, first.tolerance);
    EXPECT_CALL(mock_builder, append(first.right, 4.0, 3.0, true));

    run_monotone();
}

// The first query doubles the tolerance over [0, 4] and halves it over [4, 8]. Only the segment that touches 0 is
// exempt from the ordinary limits, and its audit request keeps them exempt.
TEST_F(quadrature_subdivider_interaction_test_t, first_query_adjusts_tolerances_and_origin_limits)
{
    static constexpr auto origin_allowance = origin_allowance_t<scalar_t>{.first_query = 16.0};
    static constexpr auto origin_limits = limits_t{.depth = origin_allowance.depth_limit, .min_width = 0.0};
    auto const accept = refinement_decision_t{.refine = false, .refinement_limited = false};

    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 0.125);
    expect_monotone_decision(first, split, accept, 0.0, 2.0 * first.tolerance, origin_limits);
    EXPECT_CALL(mock_audit, call(first, split, mean_tolerance, origin_allowance)).WillOnce(Return(true));
    EXPECT_CALL(mock_predicate, decide(first, 2.0 * first.tolerance, 0.125, origin_limits, true, true))
        .WillOnce(Return(refinement_decision_t{.refine = false, .refinement_limited = true}));
    EXPECT_CALL(mock_builder, append(first.right, 4.0, 0.125, true));

    auto const second_split = refinement(second, 5.0, 0.125);
    expect_monotone_decision(second, second_split, accept, 0.0, second.tolerance / 2.0);
    EXPECT_CALL(mock_audit, call(second, second_split, mean_tolerance, origin_allowance)).WillOnce(Return(false));
    EXPECT_CALL(mock_builder, append(second.right, 5.0, 0.125, false));

    run_monotone(origin_allowance);
}

TEST_F(quadrature_subdivider_interaction_test_t, audit_failure_propagates_before_appending)
{
    auto const sequence = InSequence{};
    auto const split = refinement(first, 4.0, 0.125);
    expect_monotone_decision(first, split, {.refine = false, .refinement_limited = false});
    EXPECT_CALL(mock_audit, call(first, split, mean_tolerance, no_first_query)).WillOnce(Throw(exception_t{71}));

    EXPECT_THAT([&] { run_monotone(); }, Throws<exception_t>(Field(&exception_t::code, 71)));
    EXPECT_THAT(stack, ElementsAre(second));
}

} // namespace
} // namespace crv::quadrature::construction
