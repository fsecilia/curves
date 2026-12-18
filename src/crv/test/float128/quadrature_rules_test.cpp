// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises quadrature rules beyond the precision of crv::float_t
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/math/abs.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/quadrature/rules_resolution_test.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::quadrature::rules {
namespace {

struct float128_quadrature_rule_test_t : Test
{
    using scalar_t = float128_t;
    using error_t = rule_error_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    gauss_kronrod_t<scalar_t> sut;

    static auto throws_rule_error(rule_error_reason_t reason, rule_operation_t operation)
    {
        return throws_diagnostic<error_t>(
            AllOf(Field(&error_t::reason, reason), Field(&error_t::operation, operation)));
    }
};

// K15 is exact here, so any remaining error comes from the constants or arithmetic
TEST_F(float128_quadrature_rule_test_t, integrates_polynomial_beyond_double_precision)
{
    auto const actual = sut.integrate(0.0Q, 1.0Q, [](scalar_t x) { return x * x; });
    EXPECT_TRUE(abs(actual - 1.0Q / 3.0Q) < 1e-30Q);
}

TEST_F(float128_quadrature_rule_test_t, rejects_nonfinite_result)
{
    EXPECT_THAT([&] { static_cast<void>(sut.integrate(0.0Q, 1.0Q, [](scalar_t) { return limits_t::quiet_NaN(); })); },
        throws_rule_error(rule_error_reason_t::result_not_finite, rule_operation_t::integrate));
}

TEST_F(float128_quadrature_rule_test_t, rejects_overflow_at_its_own_range)
{
    EXPECT_THAT([&] { static_cast<void>(sut.average(0.0Q, 1.0Q, [](scalar_t) { return limits_t::max(); })); },
        throws_rule_error(rule_error_reason_t::result_not_finite, rule_operation_t::average));
}

TEST_F(float128_quadrature_rule_test_t, rejects_collapsed_half_width)
{
    EXPECT_THAT([&] { static_cast<void>(sut.estimate(0.0Q, limits_t::denorm_min(), [](scalar_t) { return 1.0Q; })); },
        throws_rule_error(rule_error_reason_t::half_width_underflow, rule_operation_t::estimate));
}

INSTANTIATE_TYPED_TEST_SUITE_P(float128, quadrature_rule_resolution_test_t, Types<float128_t>);

} // namespace
} // namespace crv::quadrature::rules
