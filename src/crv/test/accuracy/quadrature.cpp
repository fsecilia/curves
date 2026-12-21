// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/math/compensated_accumulator.hpp>
#include <crv/math/stats.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/float128/float128.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace crv::accuracy {
namespace {

using scalar_t = float_t;
using wide_t = float128_t;
using policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
using rule_t = quadrature::rules::gauss_kronrod_t<scalar_t>;
namespace construction = quadrature::construction;
using clock_t = std::chrono::steady_clock;
constexpr auto domain_end = scalar_t{policy_t::domain_end};

// describes positive analytic integrands with independently integrable features
struct profile_t
{
    std::string_view name;
    scalar_t amplitude{};
    scalar_t center = domain_end / 2;
    scalar_t width = 1;
    scalar_t linear{};
    scalar_t cubic{};
    scalar_t exponential{};
    scalar_t piecewise_quadratic{};
    bool declared_step{};
    int_t depth_limit = policy_t::sensitivity_depth_limit;

    auto operator()(scalar_t x) const noexcept -> scalar_t
    {
        auto const t = x / domain_end;
        auto const z = 2 * t - 1;
        auto const u = std::clamp((x - center) / width + scalar_t{0.5}, scalar_t{0}, scalar_t{1});
        auto const ramp = declared_step ? static_cast<scalar_t>(x >= center) : u * u * (3 - 2 * u);
        return 1 + linear * t + cubic * t * t * t + std::expm1(exponential * t) + amplitude * ramp
            + piecewise_quadratic * (1 + z * std::abs(z));
    }

    // integrates directly over [a,b] in wide precision
    //
    // Factored divided differences avoid subtracting nearly equal prefixes.
    // Form ramp coordinates relative to the center, even when both hosted
    // shoulders round to that same coordinate.
    auto mean(wide_t a, wide_t b) const noexcept -> wide_t
    {
        if (a == b) return (*this)(static_cast<scalar_t>(a));
        auto const d = b - a;
        auto const u = a / domain_end;
        auto const v = b / domain_end;
        auto value = 1 + linear * (u + v) / 2 + cubic * (u + v) * (u * u + v * v) / 4;
        if (exponential != 0)
        {
            auto const k = static_cast<wide_t>(exponential) / domain_end;
            value += expq(k * a) * expm1q(k * d) / (k * d) - 1;
        }
        if (amplitude != 0)
        {
            if (declared_step) value += amplitude * std::clamp((b - center) / d, wide_t{0}, wide_t{1});
            else
            {
                auto const l = a - center;
                auto const r = b - center;
                auto const first = std::clamp(l / width + wide_t{0.5}, wide_t{0}, wide_t{1});
                auto const last = std::clamp(r / width + wide_t{0.5}, wide_t{0}, wide_t{1});
                auto const sum = first + last;
                auto const squares = first * first + last * last;
                auto const transition = width * (last - first) / d;
                auto const ramp_mean = squares + first * last - sum * squares / 2;
                auto const after = std::clamp((r - width / 2) / d, wide_t{0}, wide_t{1});
                value += amplitude * (transition * ramp_mean + after);
            }
        }
        if (piecewise_quadratic != 0)
        {
            auto const z0 = 2 * u - 1;
            auto const z1 = 2 * v - 1;
            auto const squares = (z0 * z0 + z0 * z1 + z1 * z1) / 3;
            auto const q = [&]() -> wide_t {
                if (z1 <= 0) return -squares;
                if (z0 >= 0) return squares;
                return (z1 + z0) * (z1 * z1 - z1 * z0 + z0 * z0) / (3 * (2 * d / domain_end));
            }();
            value += piecewise_quadratic * (1 + q);
        }
        return value;
    }
};

struct cell_t
{
    scalar_t right;
    scalar_t area;
    scalar_t estimate;
    bool limited;
};

using builder_t = construction::antiderivative_cache_builder_t<scalar_t, compensated_accumulator_t<scalar_t>>;

// records accepted cells while forwarding all cache behavior to the real builder
struct recording_builder_t
{
    builder_t inner;
    std::vector<cell_t>* cells;

    auto append(scalar_t right, scalar_t area, scalar_t estimate, bool limited) -> void
    {
        inner.append(right, area, estimate, limited);
        cells->push_back({right, area, estimate, limited});
    }

    auto finalize() && { return std::move(inner).finalize(); }
};

struct recording_builder_factory_t
{
    std::vector<cell_t>* cells;
    auto operator()() const -> recording_builder_t { return {builder_t{}, cells}; }
};

// assembles the production quadrature graph with recording at its cache boundary
template <typename integrand_t>
auto build(integrand_t integrand, std::vector<cell_t>& cells, std::vector<scalar_t> const& seeds, int_t depth)
{
    using interpolant_factory_t = construction::barycentric_interpolant_factory_t<scalar_t>;
    using parent_audit_t = construction::parent_audit_t<scalar_t, interpolant_factory_t>;
    using gap_audit_t = construction::gap_audit_t<scalar_t>;
    using residual_audit_t = construction::residual_audit_t<scalar_t, parent_audit_t, gap_audit_t>;
    using subdivider_t = construction::subdivider_t<scalar_t, construction::refinement_predicate_t<scalar_t>,
        construction::bisector_t, residual_audit_t>;
    using seeder_t = construction::stack_seeder_t<scalar_t>;
    using integrator_t
        = construction::adaptive_integrator_t<scalar_t, recording_builder_factory_t, subdivider_t, seeder_t>;
    auto integrator = integrator_t{recording_builder_factory_t{&cells},
        subdivider_t{.should_refine = construction::refinement_predicate_t<scalar_t>{},
            .bisect = construction::bisector_t{},
            .audit_residual = residual_audit_t{parent_audit_t{interpolant_factory_t{}}, gap_audit_t{}}},
        seeder_t{}};
    using integral_t = quadrature::integral_t<integrand_t, rule_t>;
    using result_t = quadrature::antiderivative_factory_t<scalar_t>::result_t<integrand_t, rule_t>;
    auto integral = integral_t{std::move(integrand), rule_t{}};
    auto result = integrator(construction::sampled_integral_t{integral}, domain_end,
        domain_end * policy_t::sensitivity_gain_tolerance, depth, seeds);
    return result_t{
        .antiderivative = quadrature::antiderivative_t<integral_t>{std::move(integral), std::move(result.cache)},
        .receipt = result.receipt,
    };
}

// adds absolute-error percentiles and exact-coordinate witnesses to shared stats
struct metrics_t
{
    stats_accumulator_t<scalar_t, scalar_t> stats;
    std::vector<scalar_t> magnitude;
    scalar_t maximum{};
    scalar_t left_at_max{};
    scalar_t x_at_max{};

    auto sample(scalar_t left, scalar_t x, wide_t error) -> void
    {
        auto const e = static_cast<scalar_t>(error);
        if (!std::isfinite(e)) throw std::runtime_error("nonfinite benchmark error");
        stats.sample(x, e);
        magnitude.push_back(std::abs(e));
        if (magnitude.back() > maximum)
        {
            maximum = magnitude.back();
            left_at_max = left;
            x_at_max = x;
        }
    }

    auto print(std::string_view name) -> void
    {
        std::ranges::sort(magnitude);
        std::cout << "  " << name << " n=" << magnitude.size();
        if (!magnitude.empty())
        {
            auto const percentile = [&](std::size_t p) { return magnitude[(magnitude.size() * p + 99) / 100 - 1]; };
            std::cout << " bias=" << stats.bias() << " rmse=" << stats.rmse() << " p50=" << percentile(50)
                      << " p95=" << percentile(95) << " p99=" << percentile(99) << " max=" << maximum
                      << " witness=" << std::hexfloat << left_at_max << ',' << x_at_max << std::defaultfloat;
        }
        std::cout << '\n';
    }
};

auto deduplicate(std::vector<scalar_t>& points) -> void
{
    std::ranges::sort(points);
    points.erase(std::unique(points.begin(), points.end()), points.end());
}

auto common_queries(profile_t const& profile) -> std::vector<scalar_t>
{
    auto points = std::vector<scalar_t>{0, domain_end, std::nextafter(scalar_t{0}, scalar_t{1})};
    auto rng = std::mt19937_64{1729};
    for (auto i = int_t{1}; i < 512; ++i) points.push_back(domain_end * static_cast<scalar_t>(i) / 512);
    for (auto i = int_t{}; i < 1024; ++i)
        points.push_back(domain_end * std::ldexp(static_cast<scalar_t>(rng() >> 11), -53));
    for (auto i = std::numeric_limits<scalar_t>::min_exponent - std::numeric_limits<scalar_t>::digits;
        i <= policy_t::log2_domain_end; i += 5)
    {
        points.push_back(std::ldexp(scalar_t{1}, i));
    }
    for (auto offset : {-2.0, -0.5, -0.25, 0.0, 0.25, 0.5, 2.0})
        points.push_back(profile.center + profile.width * offset);
    points.push_back(std::nextafter(profile.center, scalar_t{0}));
    points.push_back(std::nextafter(profile.center, domain_end));
    std::erase_if(points, [](scalar_t x) { return x < 0 || x > domain_end; });
    deduplicate(points);
    return points;
}

struct failure_t
{
    scalar_t coordinate;
    std::string message;
};

// measures production queries before doing reference arithmetic
auto query_batch(std::string_view name, auto query, std::vector<scalar_t> const& points, int_t& evaluations)
    -> std::vector<std::optional<scalar_t>>
{
    auto results = std::vector<std::optional<scalar_t>>(points.size());
    auto failures = std::vector<failure_t>{};
    evaluations = 0;
    auto const start = clock_t::now();
    for (auto i = std::size_t{}; i < points.size(); ++i)
    {
        try
        {
            results[i] = query(points[i]);
        }
        catch (quadrature::rule_exception_t<scalar_t> const& e)
        {
            failures.push_back({points[i], e.what()});
        }
        catch (quadrature::antiderivative_exception_t<scalar_t> const& e)
        {
            failures.push_back({points[i], e.what()});
        }
    }
    auto const elapsed = std::chrono::duration<scalar_t, std::micro>(clock_t::now() - start).count();
    std::cout << "  " << name << " queries=" << points.size() << " failures=" << failures.size()
              << " evaluations=" << evaluations << " us=" << elapsed << '\n';
    for (auto const& failure : failures)
    {
        std::cerr << "query failure " << name << ' ' << std::hexfloat << failure.coordinate << std::defaultfloat << ' '
                  << failure.message << '\n';
    }
    return results;
}

auto assess(std::string_view population, profile_t const& profile, auto const& integral,
    std::vector<cell_t> const& cells, std::vector<scalar_t> const& points, int_t& evaluations) -> void
{
    std::cout << "  population=" << population << '\n';
    auto const areas = query_batch("prefix", [&](scalar_t x) { return integral(x); }, points, evaluations);
    auto const means = query_batch("mean", [&](scalar_t x) { return integral.mean_integrand(x); }, points, evaluations);
    auto area_error = metrics_t{};
    auto normalized_area_error = metrics_t{};
    auto mean_error = metrics_t{};
    auto residual_error = metrics_t{};
    auto weighted_error = metrics_t{};
    auto residual_failures = int_t{};
    auto unresolved = int_t{};
    for (auto i = std::size_t{}; i < points.size(); ++i)
    {
        auto const x = points[i];
        auto const upper = std::ranges::upper_bound(cells, x, {}, &cell_t::right);
        auto const left = upper == cells.begin() ? scalar_t{0} : std::prev(upper)->right;
        auto const expected = profile.mean(0, x);
        if (areas[i])
        {
            auto const error = static_cast<wide_t>(*areas[i]) - expected * x;
            area_error.sample(left, x, error);
            if (x != 0) normalized_area_error.sample(left, x, error / x);
        }
        if (means[i]) mean_error.sample(left, x, static_cast<wide_t>(*means[i]) - expected);
        if (left == x) continue;
        if (!rule_t{}.resolves(left, x)) ++unresolved;
        try
        {
            auto const error = static_cast<wide_t>(rule_t{}.average(left, x, profile)) - profile.mean(left, x);
            residual_error.sample(left, x, error);
            weighted_error.sample(left, x, error * (static_cast<wide_t>(x) - left) / x);
        }
        catch (quadrature::rule_exception_t<scalar_t> const& e)
        {
            ++residual_failures;
            std::cerr << "residual failure [" << std::hexfloat << left << ',' << x << std::defaultfloat << "] "
                      << e.what() << '\n';
        }
    }
    area_error.print("prefix_error");
    normalized_area_error.print("normalized_prefix_error");
    mean_error.print("mean_error");
    residual_error.print("residual_mean_error");
    weighted_error.print("weighted_residual_error");
    std::cout << "  unresolved=" << unresolved << " residual_failures=" << residual_failures << '\n';
}

auto run_case(profile_t const& profile) -> void
{
    std::cout << profile.name << '\n';
    auto cells = std::vector<cell_t>{};
    auto seeds = std::vector<scalar_t>{};
    if (profile.declared_step) seeds.push_back(profile.center);
    auto evaluations = int_t{};
    auto const integrand = [&](scalar_t x) {
        ++evaluations;
        return profile(x);
    };
    auto const start = clock_t::now();
    auto const result = build(integrand, cells, seeds, profile.depth_limit);
    auto const elapsed = std::chrono::duration<scalar_t, std::micro>(clock_t::now() - start).count();
    auto const& receipt = result.receipt;
    if (static_cast<int_t>(cells.size()) != receipt.segment_count)
    {
        throw std::runtime_error("recorded cell count differs from receipt");
    }
    std::cout << "  construction cells=" << receipt.segment_count << " evaluations=" << evaluations << " us=" << elapsed
              << " requested=" << receipt.requested_tolerance << " achieved=" << receipt.achieved_error
              << " max_estimate=" << receipt.max_error << " limited=" << receipt.refinement_limited << '\n';

    auto actual_sum = wide_t{};
    auto actual_max = wide_t{};
    auto underestimated = int_t{};
    auto left = scalar_t{};
    auto boundaries = std::vector<scalar_t>{0};
    auto interiors = std::vector<scalar_t>{};
    for (auto const& cell : cells)
    {
        wide_t const error = fabsq(
            static_cast<wide_t>(cell.area) - profile.mean(left, cell.right) * (static_cast<wide_t>(cell.right) - left));
        actual_sum += error;
        actual_max = std::max(actual_max, error);
        if (error > cell.estimate) ++underestimated;
        boundaries.push_back(cell.right);
        auto const append = [&](scalar_t x) {
            if (left < x && x < cell.right) interiors.push_back(x);
        };
        append(std::nextafter(left, cell.right));
        append(std::nextafter(cell.right, left));
        for (auto i = int_t{1}; i < 16; ++i) append(std::lerp(left, cell.right, static_cast<scalar_t>(i) / 16));
        left = cell.right;
    }
    std::cout << "  actual_cell_error_sum=" << static_cast<scalar_t>(actual_sum)
              << " actual_cell_error_max=" << static_cast<scalar_t>(actual_max)
              << " underestimated_cells=" << underestimated << '\n';
    assess("common", profile, result.antiderivative, cells, common_queries(profile), evaluations);
    assess("boundaries", profile, result.antiderivative, cells, boundaries, evaluations);
    deduplicate(interiors);
    assess("interiors", profile, result.antiderivative, cells, interiors, evaluations);
}

auto run() -> int
{
    std::cout << std::setprecision(std::numeric_limits<scalar_t>::max_digits10);
    profile_t const profiles[] = {
        {.name = "constant"},
        {.name = "linear", .linear = 1},
        {.name = "cubic", .cubic = 10},
        {.name = "exponential", .exponential = 4},
        {.name = "descending", .amplitude = -0.5, .width = 30},
        {.name = "declared_step", .amplitude = 1, .center = 5, .declared_step = true},
        {.name = "interior_sharp", .amplitude = 1, .center = 117.1234565, .width = 1e-6},
        {.name = "center_low_amplitude", .amplitude = 1e-6, .width = 1e-8},
        {.name = "hosted_midpoint_collapse", .amplitude = 1, .width = 1e-15},
        {.name = "background_sharp", .amplitude = 1e-5, .center = 117.1234560005, .width = 1e-9, .linear = 1},
        {.name = "background_low", .amplitude = 1e-8, .center = 113.1234560005, .width = 1e-9, .linear = 1},
        {.name = "very_low_center", .amplitude = 3e-8, .width = 1e-8},
        {.name = "background_very_low_center", .amplitude = 3e-8, .width = 1e-8, .cubic = 10},
        {.name = "near_origin", .amplitude = 1, .center = 0.00100005, .width = 1e-7},
        {.name = "symmetric_quadratic", .linear = 0.5, .piecewise_quadratic = 0.25},
        {.name = "symmetric_quadratic_low", .linear = 0.5, .piecewise_quadratic = 1e-4},
        {.name = "limited_interior", .amplitude = 1, .center = 117.1234565, .width = 1e-6, .depth_limit = 0},
    };
    for (auto const& profile : profiles) run_case(profile);
    return EXIT_SUCCESS;
}

} // namespace
} // namespace crv::accuracy

auto main() -> int
{
    try
    {
        return crv::accuracy::run();
    }
    catch (std::exception const& e)
    {
        std::cerr << "quadrature accuracy analysis failed: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
