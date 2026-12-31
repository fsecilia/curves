// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "bisection.hpp"
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using fixed_x_t = fixed_t<int_t, 0>;
using sample_jet_t = crv::jet_t<scalar_t>;
using function_sample_t = spline::function_sample_t<sample_jet_t>;

struct subdomain_t
{
    using scalar_t = float_t;
    using x_t = fixed_x_t;
    using jet_t = sample_jet_t;

    x_t left_x;
    x_t midpoint_x;
    x_t right_x;
    function_sample_t left;
    function_sample_t midpoint;
    function_sample_t right;
};

struct target_t
{
    constexpr auto transfer(sample_jet_t jet) const noexcept -> sample_jet_t { return {jet.f + 100.0, jet.df}; }
};
constexpr auto target = target_t{};

constexpr auto make_sample(fixed_x_t x) noexcept -> function_sample_t
{
    return sample_transfer(target, sample_jet_t{from_fixed<scalar_t>(x), 1.0});
}

auto const parent = subdomain_t{
    .left_x = fixed_x_t{0},
    .midpoint_x = fixed_x_t{4},
    .right_x = fixed_x_t{9},
    .left = make_sample(fixed_x_t{0}),
    .midpoint = make_sample(fixed_x_t{4}),
    .right = make_sample(fixed_x_t{9}),
};

auto const bisector = bisector_t<bisection_t<subdomain_t>>{};

TEST(spline_bisection_test, bisects_at_exact_representable_midpoints)
{
    auto const result = bisector(target, parent);

    EXPECT_EQ(result.left.left_x, fixed_x_t{0});
    EXPECT_EQ(result.left.midpoint_x, fixed_x_t{2});
    EXPECT_EQ(result.left.right_x, fixed_x_t{4});
    EXPECT_EQ(result.left.left, parent.left);
    EXPECT_EQ(result.left.right, parent.midpoint);

    EXPECT_EQ(result.right.left_x, fixed_x_t{4});
    EXPECT_EQ(result.right.midpoint_x, fixed_x_t{6});
    EXPECT_EQ(result.right.right_x, fixed_x_t{9});
    EXPECT_EQ(result.right.left, parent.midpoint);
    EXPECT_EQ(result.right.right, parent.right);
}

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG
TEST(spline_bisection_test, fails_loudly_without_distinct_representable_midpoint)
{
    auto const unsplittable = subdomain_t{
        .left_x = fixed_x_t{0},
        .midpoint_x = fixed_x_t{0},
        .right_x = fixed_x_t{1},
        .left = make_sample(fixed_x_t{0}),
        .midpoint = make_sample(fixed_x_t{0}),
        .right = make_sample(fixed_x_t{1}),
    };

    EXPECT_DEBUG_DEATH(bisector(target, unsplittable), "distinct representable midpoint");
}
#endif

struct spline_bisection_exception_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{89};

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(sample_jet_t, transfer, (sample_jet_t), (const));
    };
    StrictMock<mock_target_t> mock_target;
};

TEST_F(spline_bisection_exception_test_t, first_new_sample_propagates_exception)
{
    EXPECT_CALL(mock_target, transfer(sample_jet_t{2.0, 1.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { bisector(mock_target, parent); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(spline_bisection_exception_test_t, second_new_sample_propagates_exception)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(sample_jet_t{2.0, 1.0})).WillOnce(Return(sample_jet_t{2.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(sample_jet_t{6.0, 1.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { bisector(mock_target, parent); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct spline_bisection_admission_test_t : spline_bisection_exception_test_t
{
    using error_t = target::curve_target_error_t<scalar_t>;

    static constexpr auto inf = std::numeric_limits<scalar_t>::infinity();
};

TEST_F(spline_bisection_admission_test_t, first_nonfinite_sample_stops_sampling)
{
    EXPECT_CALL(mock_target, transfer(sample_jet_t{2.0, 1.0})).WillOnce(Return(sample_jet_t{inf, 1.0}));
    EXPECT_THAT([&] { bisector(mock_target, parent); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 2.0}));
}

TEST_F(spline_bisection_admission_test_t, second_nonfinite_sample_is_rejected)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(sample_jet_t{2.0, 1.0})).WillOnce(Return(sample_jet_t{2.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(sample_jet_t{6.0, 1.0})).WillOnce(Return(sample_jet_t{6.0, inf}));
    EXPECT_THAT([&] { bisector(mock_target, parent); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::tangent_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 6.0}));
}

TEST_F(spline_bisection_admission_test_t, samples_only_child_midpoints)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(sample_jet_t{2.0, 1.0})).WillOnce(Return(sample_jet_t{2.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(sample_jet_t{6.0, 1.0})).WillOnce(Return(sample_jet_t{6.0, 1.0}));
    bisector(mock_target, parent);
}

} // namespace
} // namespace crv::spline
