// SPDX-License-Identifier: MIT

/// \file
/// \brief exercises residual and tolerance admission at the range of float128
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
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
struct float128_residual_test_t : Test
{
    using scalar_t = float128_t;
    using jet_t = crv::jet_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using interval_factory_t = policy_t::interval_factory_t;
    using error_t = residual_error_t<scalar_t, x_t>;

    // a constant gain of 2 that spikes at one coordinate the transfer is never sampled at
    struct spiked_target_t
    {
        scalar_t spike_coordinate;
        scalar_t spike;

        auto gain(scalar_t x) const -> scalar_t { return x == spike_coordinate ? spike : 2.0Q; }
        auto transfer(jet_t x) const -> jet_t { return {2.0Q * x.f, 2.0Q * x.df}; }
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

    // the midpoint weight 1/(1/8 + 1/2) exceeds one
    static constexpr auto left = x_t{0};
    static constexpr auto right = x_t{1} >> 2;

    static auto first_node() -> scalar_t
    {
        auto const generate_nodes = policy_t::node_generator_t{};
        return from_fixed<scalar_t>(left + to_fixed<x_t>(generate_nodes()[0] * from_fixed<scalar_t>(right - left)));
    }

    auto build(scalar_t spike) const -> interval_factory_t::result_t
    {
        auto const target = spiked_target_t{first_node(), spike};
        auto const origin = sample_transfer(target, jet_t{0.0Q, 1.0Q});
        auto const subdomain = policy_t::subdomain_factory_t{}(target, origin, left, right);
        return create_interval(target, subdomain);
    }
};

TEST_F(float128_residual_test_t, production_nodes_are_inside_open_unit_interval)
{
    auto const generate_nodes = policy_t::node_generator_t{};
    EXPECT_THAT(generate_nodes(), Each(AllOf(Gt(0.0Q), Lt(1.0Q))));
}

TEST_F(float128_residual_test_t, rejects_weighted_overflow_at_its_own_range)
{
    EXPECT_THAT([&] { static_cast<void>(build(0.9Q * limits_t::max())); },
        throws_diagnostic<error_t>(error_t{
            .reason = residual_error_reason_t::weighted_error_not_finite,
            .left = left,
            .right = right,
            .sample = left + ((right - left) >> 1),
            .value = limits_t::infinity(),
        }));
}

// The same spike overflows float64. Here the weighted error is finite, so the interval is published.
TEST_F(float128_residual_test_t, spike_beyond_float64_range_is_published)
{
    auto const spike = 0.9Q * scalar_t{std::numeric_limits<float64_t>::max()};
    auto const result = build(spike);
    ASSERT_TRUE(result && result->approximation);
    EXPECT_GT(result->approximation->residual.weighted_error, scalar_t{std::numeric_limits<float64_t>::max()});
}

TEST_F(float128_residual_test_t, predicate_rejects_negative_tolerance)
{
    using tolerance_error_t = spline_tolerance_error_t<scalar_t>;
    EXPECT_THAT([] { static_cast<void>(policy_t::subdivision_predicate_t{-1.0Q}); },
        throws_diagnostic<tolerance_error_t>(
            tolerance_error_t{.reason = spline_tolerance_error_reason_t::negative, .tolerance = -1.0Q}));
}

TEST_F(float128_residual_test_t, predicate_rejects_infinite_tolerance)
{
    using tolerance_error_t = spline_tolerance_error_t<scalar_t>;
    EXPECT_THAT([] { static_cast<void>(policy_t::subdivision_predicate_t{limits_t::infinity()}); },
        throws_diagnostic<tolerance_error_t>(tolerance_error_t{
            .reason = spline_tolerance_error_reason_t::not_finite, .tolerance = limits_t::infinity()}));
}

} // namespace
} // namespace crv::spline
