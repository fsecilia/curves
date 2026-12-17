// SPDX-License-Identifier: MIT

/// \file
/// \brief drives polynomials that overflow through the production interval factory
///
/// The samples are synthetic. Each one is finite, and each is derived from the largest scalar or a power of 2, so the
/// failures depend only on IEEE arithmetic and not on a math library.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#include "interval.hpp"
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

struct spline_interval_factory_integration_test_t : Test
{
    using scalar_t = float_t;
    using policy_t = default_spline_policy_t<scalar_t, prod_pipeline_config_t>;
    using x_t = policy_t::x_t;
    using jet_t = crv::jet_t<scalar_t>;
    using subdomain_t = policy_t::subdomain_t;
    using reason_t = segment_polynomial_error_reason_t;
    using error_t = segment_polynomial_error_t<scalar_t, x_t>;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    static constexpr auto quantum = x_t::literal(1);

    // Only residual estimation samples the target, so a strict mock shows that a failure stops before it.
    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(scalar_t, gain, (scalar_t), (const));
    };
    StrictMock<mock_target_t> mock_target;

    policy_t::interval_factory_t const sut{
        .segment_factory = spline_generator_factory_t<policy_t>{}.create_segment_factory(),
        .calc_right_gain_slope = {},
        .validate_segment = {.propagate = {.shifter = {}}},
        .accept_final_endpoint = {},
        .approximant_factory = {},
        .convert_hermite = {},
        .convert_local_coordinate = {},
        .estimate_residual = {},
    };

    static auto make_subdomain(x_t left_x, jet_t left, x_t right_x, jet_t right) -> subdomain_t
    {
        auto const midpoint_x = midpoint(left_x, right_x);
        return {
            .left_x = left_x,
            .midpoint_x = midpoint_x,
            .right_x = right_x,
            .left = {.x = from_fixed<scalar_t>(left_x), .y = left},
            .midpoint = {.x = from_fixed<scalar_t>(midpoint_x), .y = {}},
            .right = {.x = from_fixed<scalar_t>(right_x), .y = right},
        };
    }

    auto expect_rejected(subdomain_t const& subdomain, reason_t reason, std::optional<int_t> degree) const -> void
    {
        EXPECT_THAT([&] { static_cast<void>(sut(mock_target, subdomain)); },
            throws_diagnostic<error_t>(
                error_t{.reason = reason, .degree = degree, .left = subdomain.left_x, .right = subdomain.right_x}));
    }
};

TEST_F(spline_interval_factory_integration_test_t, rejects_left_tangent_scaled_by_whole_domain)
{
    expect_rejected(make_subdomain(x_t{0}, {0.0, max_value / 128}, policy_t::domain_end_fixed, {1.0, 1.0}),
        reason_t::left_tangent_not_finite, std::nullopt);
}

TEST_F(spline_interval_factory_integration_test_t, rejects_right_tangent_scaled_by_whole_domain)
{
    expect_rejected(make_subdomain(x_t{0}, {0.0, 1.0}, policy_t::domain_end_fixed, {1.0, -max_value / 128}),
        reason_t::right_tangent_not_finite, std::nullopt);
}

// The transfer is a straight line, so its exact quadratic coefficient is zero. Tripling the rise overflows first.
TEST_F(spline_interval_factory_integration_test_t, rejects_hermite_overflow_of_a_finite_line)
{
    auto const gain = max_value / 512;
    expect_rejected(make_subdomain(x_t{0}, {0.0, gain}, policy_t::domain_end_fixed, {max_value / 2, gain}),
        reason_t::normalized_coefficient_not_finite, 2);
}

// the normalized cubic coefficient is a quarter of the largest scalar, and the inverse width cubed is 8
TEST_F(spline_interval_factory_integration_test_t, rejects_local_overflow_of_a_finite_normalized_cubic)
{
    expect_rejected(make_subdomain(x_t{0}, {0.0, 0.0}, x_t{1} >> 1, {max_value / 8, 0.0}),
        reason_t::local_coefficient_not_finite, 3);
}

// Both endpoints round to the same scalar, so the transfer does not rise at all. The tangents are far below the range
// limit, but the inverse width squared is 2^104.
TEST_F(spline_interval_factory_integration_test_t, rejects_local_overflow_between_coalesced_one_quantum_endpoints)
{
    auto const left_x = x_t{4};
    auto const right_x = left_x + quantum;
    ASSERT_EQ(from_fixed<scalar_t>(left_x), from_fixed<scalar_t>(right_x));

    auto const sample = jet_t{1.0, std::ldexp(scalar_t{1}, 950)};
    expect_rejected(make_subdomain(left_x, sample, right_x, sample), reason_t::local_coefficient_not_finite, 3);
}

TEST_F(spline_interval_factory_integration_test_t, accepts_ordinary_coalesced_one_quantum_interval)
{
    auto const sample = jet_t{8.0, 2.0};
    EXPECT_CALL(mock_target, gain(scalar_t{4})).WillRepeatedly(Return(scalar_t{2}));

    auto const actual = sut(mock_target, make_subdomain(x_t{4}, sample, x_t{4} + quantum, sample));

    ASSERT_TRUE(actual);
    EXPECT_TRUE(actual->approximation);
}

// this cubic is finite at every stage, so having no encoding still asks for refinement
TEST_F(spline_interval_factory_integration_test_t, finite_cubic_without_encoding_requires_refinement)
{
    auto const gain = std::ldexp(scalar_t{1}, 67);

    auto const actual = sut(mock_target, make_subdomain(x_t{0}, {0.0, gain}, x_t{1}, {gain, gain}));

    ASSERT_TRUE(actual);
    EXPECT_FALSE(actual->approximation);
}

TEST_F(spline_interval_factory_integration_test_t, finite_cubic_without_gain_anchor_remains_a_construction_error)
{
    auto const gain = std::ldexp(scalar_t{1}, 67);

    auto const actual = sut(mock_target, make_subdomain(x_t{1}, {gain, gain}, x_t{2}, {2 * gain, gain}));

    ASSERT_FALSE(actual);
    EXPECT_EQ(actual.error(),
        (spline_construction_error_t<x_t>{
            .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
            .left = x_t{1},
            .right = x_t{2},
        }));
}

} // namespace
} // namespace crv::spline
