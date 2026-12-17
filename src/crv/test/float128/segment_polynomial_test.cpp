// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises segment polynomial validity beyond the range of crv::float_t
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

// Drives the production interval factory. The rest of the production generator cannot be built at this precision,
// because the tangent extension stores its slope in 64 bits.
struct float128_segment_polynomial_test_t : Test
{
    using scalar_t = float128_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using interval_factory_t = policy_t::interval_factory_t;
    using error_t = segment_polynomial_error_t<scalar_t, x_t>;

    struct constant_curve_t
    {
        scalar_t gain;

        auto operator()(scalar_t) const -> scalar_t { return gain; }
        auto operator()(jet_t) const -> jet_t { return {gain, 0.0Q}; }
    };

    static constexpr auto error = error_t{
        .reason = segment_polynomial_error_reason_t::normalized_coefficient_not_finite,
        .degree = 2,
        .left = x_t{0},
        .right = policy_t::domain_end_fixed,
    };

    interval_factory_t const create_interval{
        .segment_factory = spline_generator_factory_t<policy_t>{}.create_segment_factory(),
        .calc_right_gain_slope = {},
        .validate_segment = {.propagate = {.shifter = {}}},
        .accept_final_endpoint = {},
        .approximant_factory = {},
        .convert_hermite = {},
        .convert_local_coordinate = {},
        .estimate_residual = {},
    };

    // fits a constant gain over the whole domain
    auto build(scalar_t gain) const -> interval_factory_t::result_t
    {
        auto const target = gain_curve_target_t{constant_curve_t{gain}};
        auto const origin = sample_transfer(target, jet_t{0.0Q, 1.0Q});
        auto const subdomain = policy_t::subdomain_factory_t{}(target, origin, x_t{0}, policy_t::domain_end_fixed);
        return create_interval(target, subdomain);
    }
};

TEST_F(float128_segment_polynomial_test_t, rejects_hermite_overflow_at_its_own_range)
{
    EXPECT_THAT([&] { static_cast<void>(build(limits_t::max() / 512.0Q)); }, throws_diagnostic<error_t>(error));
}

// The same stage overflows float64. Here the cubic is finite, so it only lacks an encoding.
TEST_F(float128_segment_polynomial_test_t, polynomial_beyond_float64_range_requires_refinement)
{
    auto const result = build(scalar_t{std::numeric_limits<float64_t>::max()} / 512.0Q);
    ASSERT_TRUE(result);
    EXPECT_FALSE(result->approximation);
}

TEST_F(float128_segment_polynomial_test_t, accepts_ordinary_gain)
{
    auto const result = build(2.0Q);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result->approximation);
}

TEST_F(float128_segment_polynomial_test_t, message_describes_interval)
{
    EXPECT_STREQ((segment_polynomial_exception_t<scalar_t, x_t>{error}.what()),
        "segment polynomial failed: normalized_coefficient_not_finite at degree 2 over "
        "[0 (0), 1152921504606846976 (256)]");
}

} // namespace
} // namespace crv::spline
