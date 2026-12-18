// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdivision_predicate.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <optional>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using x_t = fixed_t<int_t, 0>;

struct subdomain_t
{
    x_t left_x;
    x_t midpoint_x;
    x_t right_x;
};

struct residual_t
{
    scalar_t scale;
    scalar_t metric_error;
};

struct approximation_t
{
    residual_t residual;
};

struct interval_t
{
    subdomain_t subdomain;
    std::optional<approximation_t> approximation;
};

constexpr auto global_tolerance = 1e-4;
constexpr auto log2_min_width = 1; // min AMR-created child width = 2
using sut_t = subdivision_predicate_t<scalar_t, x_t, log2_min_width>;
constexpr auto sut = sut_t{global_tolerance};

static_assert(sut.global_tolerance() == global_tolerance);

static_assert(sut(interval_t{.subdomain = {x_t{0}, x_t{4}, x_t{9}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1.0}}}));

// odd width is fine when both resulting children satisfy min_width
static_assert(sut(interval_t{.subdomain = {x_t{0}, x_t{2}, x_t{5}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1.0}}}));

// min_width constrains newly created children, not the location of existing knots
static_assert(!sut(interval_t{.subdomain = {x_t{0}, x_t{1}, x_t{3}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1.0}}}));

// no distinct representable midpoint
static_assert(!sut(interval_t{.subdomain = {x_t{0}, x_t{0}, x_t{1}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1.0}}}));

static_assert(!sut(interval_t{.subdomain = {x_t{0}, x_t{4}, x_t{9}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1e-5}}}));
static_assert(!sut(interval_t{.subdomain = {x_t{0}, x_t{4}, x_t{9}},
    .approximation = approximation_t{.residual = {.scale = 1e6, .metric_error = 5e-9}}}));

//
// effective tolerance
//

struct subdivision_predicate_tolerance_test_t : Test
{
    using limits_t = std::numeric_limits<scalar_t>;

    // the subdomain is wide enough to split, so only the error comparison decides
    static constexpr auto measured(scalar_t scale, scalar_t metric_error) -> interval_t
    {
        return {.subdomain = {x_t{0}, x_t{4}, x_t{9}},
            .approximation = approximation_t{.residual = {.scale = scale, .metric_error = metric_error}}};
    }
};

// equality passes, so an interval exactly at the threshold converges
static_assert(!sut(subdivision_predicate_tolerance_test_t::measured(1.0, global_tolerance)));
static_assert(sut(subdivision_predicate_tolerance_test_t::measured(1.0, 2 * global_tolerance)));

// zero tolerance compares against the noise floor alone
constexpr auto noise_only = sut_t{0.0};
static_assert(!noise_only(subdivision_predicate_tolerance_test_t::measured(1.0, sut_t::relative_noise_margin)));
static_assert(noise_only(subdivision_predicate_tolerance_test_t::measured(1.0, 2 * sut_t::relative_noise_margin)));

// zero scale and zero tolerance accept only zero error
static_assert(!noise_only(subdivision_predicate_tolerance_test_t::measured(0.0, 0.0)));
static_assert(
    noise_only(subdivision_predicate_tolerance_test_t::measured(0.0, std::numeric_limits<scalar_t>::denorm_min())));

// the noise floor dominates a smaller tolerance at large scale
static_assert(!sut(subdivision_predicate_tolerance_test_t::measured(1e12, 1e12 * sut_t::relative_noise_margin)));
static_assert(sut(subdivision_predicate_tolerance_test_t::measured(1e12, 2e12 * sut_t::relative_noise_margin)));

// the largest finite scale gives a finite noise floor
static_assert(!sut(subdivision_predicate_tolerance_test_t::measured(
    std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::max() * sut_t::relative_noise_margin)));
static_assert(sut(subdivision_predicate_tolerance_test_t::measured(
    std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::max())));

// a converged interval stays converged when it is too narrow to split
static_assert(!sut(interval_t{.subdomain = {x_t{0}, x_t{1}, x_t{3}},
    .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 0.0}}}));

TEST_F(subdivision_predicate_tolerance_test_t, accepts_negative_zero)
{
    EXPECT_EQ(sut_t{-0.0}.global_tolerance(), 0.0);
}

//
// tolerance admission
//

struct invalid_tolerance_case_t
{
    char const* name;
    scalar_t tolerance;
    spline_tolerance_error_reason_t reason;
};

struct subdivision_predicate_invalid_tolerance_test_t : Test, WithParamInterface<invalid_tolerance_case_t>
{
    using error_t = spline_tolerance_error_t<scalar_t>;
};

TEST_P(subdivision_predicate_invalid_tolerance_test_t, rejects_at_construction)
{
    auto const [name, tolerance, reason] = GetParam();
    EXPECT_THAT(
        [&] { static_cast<void>(sut_t{tolerance}); }, throws_diagnostic<error_t>(Field(&error_t::reason, reason)));
}

invalid_tolerance_case_t const invalid_tolerance_cases[] = {
    {"nan", std::numeric_limits<scalar_t>::quiet_NaN(), spline_tolerance_error_reason_t::not_finite},
    {"negative_infinity", -std::numeric_limits<scalar_t>::infinity(), spline_tolerance_error_reason_t::not_finite},
    {"negative", -1e-4, spline_tolerance_error_reason_t::negative},
    {"smallest_negative", -std::numeric_limits<scalar_t>::denorm_min(), spline_tolerance_error_reason_t::negative},
    {"positive_infinity", std::numeric_limits<scalar_t>::infinity(), spline_tolerance_error_reason_t::not_finite},
};
INSTANTIATE_TEST_SUITE_P(values, subdivision_predicate_invalid_tolerance_test_t, ValuesIn(invalid_tolerance_cases),
    test_name_generator_t<invalid_tolerance_case_t>{});

// the production fixed format under the current floor and a finer prospective one
namespace production_format_tests {

using x_t = fixed_t<int64_t, 52>;

struct subdomain_t
{
    x_t left_x;
    x_t midpoint_x;
    x_t right_x;
};

struct interval_t
{
    subdomain_t subdomain;
    std::optional<approximation_t> approximation;
};

// creates an unconverged interval starting at 1/2 with width 2^log2_width
constexpr auto unconverged(int_t log2_width) -> interval_t
{
    auto const left = x_t{1} >> 1;
    auto const half = x_t{1} >> (1 - log2_width);
    return {.subdomain = {left, left + half, left + half + half},
        .approximation = approximation_t{.residual = {.scale = 1.0, .metric_error = 1.0}}};
}

constexpr auto current = subdivision_predicate_t<scalar_t, x_t, -10>{global_tolerance};
constexpr auto prospective = subdivision_predicate_t<scalar_t, x_t, -16>{global_tolerance};

static_assert(current(unconverged(-9)));
static_assert(!current(unconverged(-10)));
static_assert(prospective(unconverged(-10)));
static_assert(prospective(unconverged(-15)));
static_assert(!prospective(unconverged(-16)));

} // namespace production_format_tests

} // namespace
} // namespace crv::spline
