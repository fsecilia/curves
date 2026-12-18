// SPDX-License-Identifier: MIT

/// \file
/// \brief derives the integrand of the factory test that overflows only the compensation of the running area
/// \copyright Copyright (C) 2026 Frank Secilia
///
/// quadrature_cache_compensation_integration_test_t in src/crv/quadrature/antiderivative_factory_test.cpp needs two
/// segments whose accepted areas overflow the compensation of the running area while the sum stays finite. That
/// happens only when the second area is exactly the largest scalar, and the first is a total that rounds up by half a
/// unit when the largest scalar is added to it.
///
/// Bisection accepts the sum of the two child estimates. A constant integrand over [256, 512] makes that sum fall a
/// unit short of the largest scalar, and the next larger constant makes the rule overflow. So the test raises one
/// sample instead: 448, the center of the right child, which the parent rule does not sample. This program searches
/// upward from the constant for the smallest spike that makes the children sum to exactly the largest scalar, then
/// checks the resulting accumulator state. The factory test itself confirms that refinement accepts both segments.
///
/// The constants depend on the exact arithmetic of the production rule. Rerun this if the rule's nodes, weights, or
/// summation order change and the test's precondition fails. Its CMake target is compensation_overflow_spike.

#include <crv/lib.hpp>
#include <crv/math/compensated_accumulator.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/quadrature/rules.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>

namespace crv {
namespace {

using scalar_t = float_t;
using rule_t = quadrature::rules::gauss_kronrod_t<scalar_t>;

constexpr auto max_value = std::numeric_limits<scalar_t>::max();
constexpr auto knot = scalar_t{256};
constexpr auto domain_end = scalar_t{512};
constexpr auto spike_coordinate = scalar_t{448};

// matches the total in the cache builder's compensation test
constexpr auto left_area = scalar_t{-0x1.7600f3d6a0aebp+1022};
constexpr auto right_base = max_value / 256;

// limits the search to a few thousand units above the base; the current rule needs 7
constexpr auto max_search_steps = int_t{4096};

/// piecewise constant integrand with one raised sample in [256, 512]
struct integrand_t
{
    scalar_t spike_value;

    auto operator()(scalar_t x) const -> scalar_t
    {
        if (x < knot) return left_area / knot;
        return x == spike_coordinate ? spike_value : right_base;
    }
};

/// sums the child estimates, as bisection does for the area it accepts
auto refined_area(rule_t const& rule, integrand_t const& integrand, scalar_t left, scalar_t right) -> scalar_t
{
    auto const middle = std::midpoint(left, right);
    return rule.integrate(left, middle, integrand) + rule.integrate(middle, right, integrand);
}

/// finds the smallest spike that makes the refined area of [256, 512] exactly the largest scalar
auto find_spike(rule_t const& rule) -> std::optional<scalar_t>
{
    auto spike_value = right_base;
    for (auto step = int_t{0}; step < max_search_steps; ++step, spike_value = std::nextafter(spike_value, max_value))
    {
        try
        {
            if (refined_area(rule, integrand_t{spike_value}, knot, domain_end) == max_value) return spike_value;
        }
        catch (quadrature::rule_exception_t<scalar_t> const&)
        {
            // a child estimate overflowed; a larger spike only makes that worse
            return std::nullopt;
        }
    }
    return std::nullopt;
}

auto run() -> int
{
    auto const rule = rule_t{};
    auto& out = std::cout;
    out << std::hexfloat;

    auto const spike_value = find_spike(rule);
    if (!spike_value)
    {
        std::cerr << "no spike makes the refined area of [256, 512] exactly the largest scalar\n";
        return 1;
    }

    auto const integrand = integrand_t{*spike_value};
    auto const first_area = refined_area(rule, integrand, scalar_t{0}, knot);
    auto const second_area = refined_area(rule, integrand, knot, domain_end);
    auto const parent_area = rule.integrate(knot, domain_end, integrand);

    auto running_area = compensated_accumulator_t<scalar_t>{};
    running_area += first_area;
    running_area += second_area;

    out << "right_base = " << right_base << "\n"
        << "spike_value = " << *spike_value << "\n"
        << "refined area of [0, 256] = " << first_area
        << (first_area == left_area ? " (left_area)" : " (NOT left_area)") << "\n"
        << "refined area of [256, 512] = " << second_area << "\n"
        << "parent area of [256, 512] = " << parent_area << "\n"
        << "running area: sum = " << running_area.sum << ", compensation = " << running_area.compensation << "\n";

    auto const reproduces = first_area == left_area && std::isfinite(parent_area) && std::isfinite(running_area.sum)
        && !isfinite(running_area);
    if (!reproduces)
    {
        std::cerr << "these areas do not overflow the compensation alone\n";
        return 1;
    }

    out << "compensation-only overflow reproduced\n";
    return 0;
}

} // namespace
} // namespace crv

auto main() -> int
{
    return crv::run();
}
