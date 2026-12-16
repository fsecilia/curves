// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "subdivision_predicate.hpp"
#include <crv/test/test.hpp>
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
constexpr auto sut = subdivision_predicate_t<scalar_t, x_t, log2_min_width>{.global_tolerance = global_tolerance};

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

constexpr auto current = subdivision_predicate_t<scalar_t, x_t, -10>{.global_tolerance = global_tolerance};
constexpr auto prospective = subdivision_predicate_t<scalar_t, x_t, -16>{.global_tolerance = global_tolerance};

static_assert(current(unconverged(-9)));
static_assert(!current(unconverged(-10)));
static_assert(prospective(unconverged(-10)));
static_assert(prospective(unconverged(-15)));
static_assert(!prospective(unconverged(-16)));

} // namespace production_format_tests

} // namespace
} // namespace crv::spline
