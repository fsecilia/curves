// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdomain_factory.hpp"
#include <crv/spline/construction/segment/amr/interval.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline::seed {
namespace {

using scalar_t = float_t;
using x_t = fixed_t<int_t, 8>;
using subdomain_t = spline::subdomain_t<scalar_t, x_t>;
using jet_t = subdomain_t::jet_t;
using function_sample_t = subdomain_t::function_sample_t;
using sut_t = subdomain_factory_t<x_t, subdomain_t>;

struct target_t
{
    constexpr auto transfer(jet_t input) const noexcept -> jet_t { return input; }
};
constexpr auto target = target_t{};
constexpr auto sample = [](jet_t input) noexcept -> function_sample_t { return {.x = input.f, .y = input}; };

TEST(spline_seed_subdomain_factory_test, preserves_exact_non_dyadic_endpoints)
{
    auto const left = x_t::literal(100);
    auto const right = x_t::literal(105); // odd raw width
    auto const left_sample = sample(jet_t{from_fixed<scalar_t>(left), 1.0});

    auto const actual = sut_t{}(target, left_sample, left, right);

    EXPECT_EQ(actual.left_x, left);
    EXPECT_EQ(actual.midpoint_x, x_t::literal(102));
    EXPECT_EQ(actual.right_x, right);
    EXPECT_EQ(actual.left, left_sample);
    EXPECT_EQ(actual.midpoint.x, from_fixed<scalar_t>(actual.midpoint_x));
    EXPECT_EQ(actual.right.x, from_fixed<scalar_t>(right));
}

TEST(spline_seed_subdomain_factory_test, permits_adjacent_representable_endpoints)
{
    auto const left = x_t::literal(100);
    auto const right = x_t::literal(101);
    auto const left_sample = sample(jet_t{from_fixed<scalar_t>(left), 1.0});

    auto const actual = sut_t{}(target, left_sample, left, right);

    EXPECT_EQ(actual.left_x, left);
    EXPECT_EQ(actual.midpoint_x, left);
    EXPECT_EQ(actual.right_x, right);
}

struct spline_seed_subdomain_exception_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{89};

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(jet_t, transfer, (jet_t), (const));
    };
    StrictMock<mock_target_t> mock_target;
    x_t const left{1};
    x_t const right{5};
    function_sample_t const left_sample = sample(jet_t{1.0, 1.0});
};

TEST_F(spline_seed_subdomain_exception_test_t, first_new_sample_propagates_exception)
{
    EXPECT_CALL(mock_target, transfer(jet_t{3.0, 1.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut_t{}(mock_target, left_sample, left, right); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(spline_seed_subdomain_exception_test_t, second_new_sample_propagates_exception)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{3.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(jet_t{5.0, 1.0})).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut_t{}(mock_target, left_sample, left, right); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct spline_seed_subdomain_admission_test_t : spline_seed_subdomain_exception_test_t
{
    using error_t = target::curve_target_error_t<scalar_t>;

    static constexpr auto inf = std::numeric_limits<scalar_t>::infinity();
};

TEST_F(spline_seed_subdomain_admission_test_t, nonfinite_midpoint_stops_sampling)
{
    EXPECT_CALL(mock_target, transfer(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{inf, 1.0}));
    EXPECT_THAT([&] { sut_t{}(mock_target, left_sample, left, right); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 3.0}));
}

TEST_F(spline_seed_subdomain_admission_test_t, nonfinite_right_endpoint_is_rejected)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{3.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(jet_t{5.0, 1.0})).WillOnce(Return(jet_t{5.0, inf}));
    EXPECT_THAT([&] { sut_t{}(mock_target, left_sample, left, right); },
        throws_diagnostic<error_t>(error_t{.reason = target::curve_target_error_reason_t::tangent_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 5.0}));
}

TEST_F(spline_seed_subdomain_admission_test_t, reuses_left_sample_without_evaluating_it)
{
    InSequence sequence;
    EXPECT_CALL(mock_target, transfer(jet_t{3.0, 1.0})).WillOnce(Return(jet_t{3.0, 1.0}));
    EXPECT_CALL(mock_target, transfer(jet_t{5.0, 1.0})).WillOnce(Return(jet_t{5.0, 1.0}));
    EXPECT_EQ(sut_t{}(mock_target, left_sample, left, right).left, left_sample);
}

} // namespace
} // namespace crv::spline::seed
