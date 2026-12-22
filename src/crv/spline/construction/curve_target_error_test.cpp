// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_target_error.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <limits>
#include <stdexcept>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using limits_t = std::numeric_limits<scalar_t>;
using reason_t = curve_target_error_reason_t;
using operation_t = curve_target_operation_t;
using error_t = curve_target_error_t<scalar_t>;

static_assert(std::derived_from<curve_target_exception_t<scalar_t>, std::runtime_error>);

static_assert(error_name(reason_t::input_tangent_not_finite) == "input_tangent_not_finite");
static_assert(error_name(reason_t::primal_not_finite) == "primal_not_finite");
static_assert(error_name(reason_t::tangent_not_finite) == "tangent_not_finite");
static_assert(error_name(reason_t::coordinate_before_first_query) == "coordinate_before_first_query");

static_assert(operation_name(operation_t::gain) == "gain");
static_assert(operation_name(operation_t::gain_jet) == "gain jet");
static_assert(operation_name(operation_t::transfer) == "transfer");
static_assert(operation_name(operation_t::transfer_jet) == "transfer jet");

// every finite result is ordinary, whatever its sign or size
static_assert(require_finite_result(scalar_t{-2.5}, operation_t::gain, scalar_t{3}) == -2.5);
static_assert(require_finite_result(limits_t::lowest(), operation_t::gain, scalar_t{3}) == limits_t::lowest());
static_assert(require_finite_result(jet_t{-2.5, 0.0}, operation_t::gain_jet, scalar_t{3}) == jet_t{-2.5, 0.0});
static_assert(require_finite_result(jet_t{0.0, limits_t::lowest()}, operation_t::transfer_jet, scalar_t{3})
    == jet_t{0.0, limits_t::lowest()});

struct curve_target_error_test_t : Test
{
    static constexpr auto error = error_t{
        .reason = reason_t::tangent_not_finite,
        .operation = operation_t::transfer_jet,
        .coordinate = 2.5,
    };
};

TEST_F(curve_target_error_test_t, message_describes_operation_reason_and_coordinate)
{
    EXPECT_EQ(diagnostic_message(error), "curve target transfer jet failed: tangent_not_finite at 2.5");
}

TEST_F(curve_target_error_test_t, exception_carries_diagnostic_and_message)
{
    auto const exception = curve_target_exception_t<scalar_t>{error};
    EXPECT_EQ(exception.diagnostic(), error);
    EXPECT_STREQ(exception.what(), "curve target transfer jet failed: tangent_not_finite at 2.5");
}

TEST_F(curve_target_error_test_t, invalid_primal_takes_precedence_over_invalid_tangent)
{
    auto const result = jet_t{limits_t::quiet_NaN(), limits_t::infinity()};
    EXPECT_THAT([&] { require_finite_result(result, operation_t::gain_jet, scalar_t{2.5}); },
        throws_diagnostic<error_t>(
            error_t{.reason = reason_t::primal_not_finite, .operation = operation_t::gain_jet, .coordinate = 2.5}));
}

struct nonfinite_result_case_t
{
    char const* name;
    scalar_t value;
};

struct curve_target_nonfinite_result_test_t : curve_target_error_test_t, WithParamInterface<nonfinite_result_case_t>
{};

TEST_P(curve_target_nonfinite_result_test_t, rejects_scalar)
{
    EXPECT_THAT([] { require_finite_result(GetParam().value, operation_t::transfer, scalar_t{2.5}); },
        throws_diagnostic<error_t>(
            error_t{.reason = reason_t::primal_not_finite, .operation = operation_t::transfer, .coordinate = 2.5}));
}

TEST_P(curve_target_nonfinite_result_test_t, rejects_jet_primal)
{
    EXPECT_THAT([] { require_finite_result(jet_t{GetParam().value, 1.0}, operation_t::transfer_jet, scalar_t{2.5}); },
        throws_diagnostic<error_t>(
            error_t{.reason = reason_t::primal_not_finite, .operation = operation_t::transfer_jet, .coordinate = 2.5}));
}

TEST_P(curve_target_nonfinite_result_test_t, rejects_jet_tangent)
{
    EXPECT_THAT([] { require_finite_result(jet_t{1.0, GetParam().value}, operation_t::transfer_jet, scalar_t{2.5}); },
        throws_diagnostic<error_t>(error));
}

nonfinite_result_case_t const nonfinite_result_cases[] = {
    {"nan", limits_t::quiet_NaN()},
    {"positive_infinity", limits_t::infinity()},
    {"negative_infinity", -limits_t::infinity()},
};
INSTANTIATE_TEST_SUITE_P(values, curve_target_nonfinite_result_test_t, ValuesIn(nonfinite_result_cases),
    test_name_generator_t<nonfinite_result_case_t>{});

} // namespace
} // namespace crv::spline
