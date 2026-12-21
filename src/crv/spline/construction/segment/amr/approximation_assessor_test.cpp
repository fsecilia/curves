// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "approximation_assessor.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::spline {
namespace {

struct approximation_assessor_test_t : Test
{
    using scalar_t = float_t;
    using sut_t = approximation_assessor_t<scalar_t>;
    using limits_t = std::numeric_limits<scalar_t>;

    struct residual_t
    {
        scalar_t metric_error;
        scalar_t weighted_error;
        scalar_t scale;
    };

    // 64 epsilon, spelled independently of the component
    static constexpr auto noise_margin = limits_t::epsilon() * scalar_t{64};
    static_assert(sut_t::relative_noise_margin == noise_margin);

    // The tolerance and scales are powers of two, so every expected threshold is exact.
    static constexpr auto tolerance = scalar_t{1} / scalar_t{8192};

    // both tolerances are equal at this scale
    static constexpr auto coincident_scale = tolerance / noise_margin;
    static_assert(coincident_scale * noise_margin == tolerance);

    // the noise allowance dominates at this scale
    static constexpr auto large_scale = coincident_scale * 1024;
    static constexpr auto large_noise_floor = large_scale * noise_margin;

    // returns the least scalar above a power of two
    static constexpr auto next_above(scalar_t power_of_two) -> scalar_t
    {
        return power_of_two * (scalar_t{1} + limits_t::epsilon());
    }
};

TEST_F(approximation_assessor_test_t, exposes_requested_tolerance)
{
    EXPECT_EQ(sut_t{tolerance}.requested_tolerance(), tolerance);
}

// negative zero compares equal to zero, so it is a valid request
TEST_F(approximation_assessor_test_t, accepts_negative_zero)
{
    EXPECT_EQ(sut_t{-0.0}.requested_tolerance(), 0.0);
}

// usable where the policy's tolerance is a compile-time constant
static_assert(approximation_assessor_t<float_t>{1.0}(
                  approximation_assessor_test_t::residual_t{.metric_error = 1.0, .weighted_error = 2.0, .scale = 1.0})
                  .quality
    == approximation_quality_t::meets_requested_tolerance);

//
// quality
//

struct quality_case_t
{
    using scalar_t = approximation_assessor_test_t::scalar_t;

    char const* name;
    scalar_t requested_tolerance;
    scalar_t scale;
    scalar_t metric_error;
    approximation_quality_t expected;
};

struct approximation_assessor_quality_test_t : approximation_assessor_test_t, WithParamInterface<quality_case_t>
{
    // weights the error to contradict the expected quality, so reading it in place of the metric error fails
    static constexpr auto contradictory_weighted_error(approximation_quality_t expected) -> scalar_t
    {
        return expected == approximation_quality_t::exceeds_effective_tolerance ? scalar_t{0} : limits_t::max();
    }
};

TEST_P(approximation_assessor_quality_test_t, assesses_metric_error)
{
    auto const& param = GetParam();
    auto const residual = residual_t{
        .metric_error = param.metric_error,
        .weighted_error = contradictory_weighted_error(param.expected),
        .scale = param.scale,
    };

    EXPECT_EQ(sut_t{param.requested_tolerance}(residual).quality, param.expected);
}

using fixture_t = approximation_assessor_test_t;
using limits_t = fixture_t::limits_t;
using enum approximation_quality_t;

// The requested tolerance is larger than the noise allowance. Equality passes, and the next scalar does not.
quality_case_t const requested_dominates_cases[] = {
    {"zero_error", fixture_t::tolerance, 1.0, 0.0, meets_requested_tolerance},
    {"below_requested", fixture_t::tolerance, 1.0, fixture_t::tolerance / 2, meets_requested_tolerance},
    {"at_requested", fixture_t::tolerance, 1.0, fixture_t::tolerance, meets_requested_tolerance},
    {"above_requested", fixture_t::tolerance, 1.0, fixture_t::next_above(fixture_t::tolerance),
        exceeds_effective_tolerance},
    {"largest_error", fixture_t::tolerance, 1.0, limits_t::max(), exceeds_effective_tolerance},
    {"at_requested_without_scale", fixture_t::tolerance, 0.0, fixture_t::tolerance, meets_requested_tolerance},
    {"above_requested_without_scale", fixture_t::tolerance, 0.0, fixture_t::next_above(fixture_t::tolerance),
        exceeds_effective_tolerance},
};
INSTANTIATE_TEST_SUITE_P(requested_dominates, approximation_assessor_quality_test_t,
    ValuesIn(requested_dominates_cases), test_name_generator_t<quality_case_t>{});

// At this scale both thresholds are one value, which meets the requested tolerance. One step larger in scale moves the
// allowance one step past it.
quality_case_t const coincident_cases[] = {
    {"at_both", fixture_t::tolerance, fixture_t::coincident_scale, fixture_t::tolerance, meets_requested_tolerance},
    {"above_both", fixture_t::tolerance, fixture_t::coincident_scale, fixture_t::next_above(fixture_t::tolerance),
        exceeds_effective_tolerance},
    {"at_least_allowance_above_requested", fixture_t::tolerance, fixture_t::next_above(fixture_t::coincident_scale),
        fixture_t::next_above(fixture_t::tolerance), meets_effective_tolerance},
};
INSTANTIATE_TEST_SUITE_P(coincident, approximation_assessor_quality_test_t, ValuesIn(coincident_cases),
    test_name_generator_t<quality_case_t>{});

// The noise allowance is larger than the requested tolerance. It must not hide that the requested tolerance was met.
quality_case_t const noise_dominates_cases[] = {
    {"at_requested", fixture_t::tolerance, fixture_t::large_scale, fixture_t::tolerance, meets_requested_tolerance},
    {"above_requested", fixture_t::tolerance, fixture_t::large_scale, fixture_t::next_above(fixture_t::tolerance),
        meets_effective_tolerance},
    {"at_allowance", fixture_t::tolerance, fixture_t::large_scale, fixture_t::large_noise_floor,
        meets_effective_tolerance},
    {"above_allowance", fixture_t::tolerance, fixture_t::large_scale,
        fixture_t::next_above(fixture_t::large_noise_floor), exceeds_effective_tolerance},

    // the allowance of the largest scale stays finite, so it cannot accept every error
    {"at_largest_allowance", fixture_t::tolerance, limits_t::max(), limits_t::max() * fixture_t::noise_margin,
        meets_effective_tolerance},
    {"above_largest_allowance", fixture_t::tolerance, limits_t::max(), limits_t::max(), exceeds_effective_tolerance},
};
INSTANTIATE_TEST_SUITE_P(noise_dominates, approximation_assessor_quality_test_t, ValuesIn(noise_dominates_cases),
    test_name_generator_t<quality_case_t>{});

// Only an exact approximation meets a request for zero error. The allowance is the whole effective tolerance.
quality_case_t const zero_tolerance_cases[] = {
    {"zero_error", 0.0, 1.0, 0.0, meets_requested_tolerance},
    {"smallest_error", 0.0, 1.0, limits_t::denorm_min(), meets_effective_tolerance},
    {"at_allowance", 0.0, 1.0, fixture_t::noise_margin, meets_effective_tolerance},
    {"above_allowance", 0.0, 1.0, fixture_t::next_above(fixture_t::noise_margin), exceeds_effective_tolerance},
    {"zero_error_without_scale", 0.0, 0.0, 0.0, meets_requested_tolerance},
    {"smallest_error_without_scale", 0.0, 0.0, limits_t::denorm_min(), exceeds_effective_tolerance},

    // the allowance of the smallest scale rounds to zero
    {"smallest_error_and_scale", 0.0, limits_t::denorm_min(), limits_t::denorm_min(), exceeds_effective_tolerance},
};
INSTANTIATE_TEST_SUITE_P(zero_tolerance, approximation_assessor_quality_test_t, ValuesIn(zero_tolerance_cases),
    test_name_generator_t<quality_case_t>{});

//
// effective tolerance
//

struct effective_tolerance_case_t
{
    using scalar_t = approximation_assessor_test_t::scalar_t;

    char const* name;
    scalar_t requested_tolerance;
    scalar_t scale;
    scalar_t metric_error;
    scalar_t expected;
};

struct approximation_assessor_effective_tolerance_test_t : approximation_assessor_test_t,
                                                           WithParamInterface<effective_tolerance_case_t>
{};

TEST_P(approximation_assessor_effective_tolerance_test_t, reports_larger_of_request_and_allowance)
{
    auto const& param = GetParam();
    auto const residual
        = residual_t{.metric_error = param.metric_error, .weighted_error = limits_t::max(), .scale = param.scale};

    EXPECT_EQ(sut_t{param.requested_tolerance}(residual).effective_tolerance, param.expected);
}

// one step above the coincident scale is the least allowance that replaces the request
effective_tolerance_case_t const effective_tolerance_cases[] = {
    {"request_without_scale", fixture_t::tolerance, 0.0, 0.0, fixture_t::tolerance},
    {"request_dominates", fixture_t::tolerance, 1.0, limits_t::max(), fixture_t::tolerance},
    {"coincident", fixture_t::tolerance, fixture_t::coincident_scale, 0.0, fixture_t::tolerance},
    {"least_dominant_allowance", fixture_t::tolerance, fixture_t::next_above(fixture_t::coincident_scale), 0.0,
        fixture_t::next_above(fixture_t::tolerance)},

    // the allowance is reported whichever quality the error has
    {"allowance_when_request_met", fixture_t::tolerance, fixture_t::large_scale, 0.0, fixture_t::large_noise_floor},
    {"allowance_when_allowance_met", fixture_t::tolerance, fixture_t::large_scale, fixture_t::large_noise_floor,
        fixture_t::large_noise_floor},
    {"allowance_when_exceeded", fixture_t::tolerance, fixture_t::large_scale, limits_t::max(),
        fixture_t::large_noise_floor},

    {"zero_request", 0.0, 1.0, 0.0, fixture_t::noise_margin},
    {"zero_request_without_scale", 0.0, 0.0, limits_t::denorm_min(), 0.0},
    {"largest_scale", fixture_t::tolerance, limits_t::max(), 0.0, limits_t::max() * fixture_t::noise_margin},
};
INSTANTIATE_TEST_SUITE_P(cases, approximation_assessor_effective_tolerance_test_t, ValuesIn(effective_tolerance_cases),
    test_name_generator_t<effective_tolerance_case_t>{});

//
// tolerance admission
//

struct invalid_tolerance_case_t
{
    char const* name;
    approximation_assessor_test_t::scalar_t tolerance;
    spline_tolerance_error_reason_t reason;
};

struct approximation_assessor_invalid_tolerance_test_t : approximation_assessor_test_t,
                                                         WithParamInterface<invalid_tolerance_case_t>
{
    using error_t = spline_tolerance_error_t<scalar_t>;
};

TEST_P(approximation_assessor_invalid_tolerance_test_t, rejects_at_construction)
{
    auto const [name, tolerance, reason] = GetParam();
    EXPECT_THAT(
        [&] { static_cast<void>(sut_t{tolerance}); }, throws_diagnostic<error_t>(Field(&error_t::reason, reason)));
}

invalid_tolerance_case_t const invalid_tolerance_cases[] = {
    {"nan", limits_t::quiet_NaN(), spline_tolerance_error_reason_t::not_finite},
    {"negative_infinity", -limits_t::infinity(), spline_tolerance_error_reason_t::not_finite},
    {"negative", -1e-4, spline_tolerance_error_reason_t::negative},
    {"smallest_negative", -limits_t::denorm_min(), spline_tolerance_error_reason_t::negative},
    {"positive_infinity", limits_t::infinity(), spline_tolerance_error_reason_t::not_finite},
};
INSTANTIATE_TEST_SUITE_P(values, approximation_assessor_invalid_tolerance_test_t, ValuesIn(invalid_tolerance_cases),
    test_name_generator_t<invalid_tolerance_case_t>{});

} // namespace
} // namespace crv::spline
