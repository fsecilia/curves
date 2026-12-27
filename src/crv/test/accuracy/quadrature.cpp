// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/math/stats.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/float128/float128.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <random>
#include <sstream>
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
using production_factory_t = quadrature::antiderivative_factory_t<scalar_t>;
using production_monotone_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
using rule_t = production_factory_t::default_rule_t;
using cache_builder_factory_t = production_factory_t::cache_builder_factory_t;
static_assert(std::same_as<rule_t, production_monotone_factory_t::default_rule_t>);
static_assert(std::same_as<cache_builder_factory_t, production_monotone_factory_t::cache_builder_factory_t>);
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

using builder_t = cache_builder_factory_t::builder_t;

// records accepted cells while forwarding all cache behavior to the real builder
struct recording_builder_t
{
    builder_t inner;
    std::vector<cell_t>& cells;

    auto append(scalar_t right, scalar_t area, scalar_t estimate, bool limited) -> void
    {
        inner.append(right, area, estimate, limited);
        cells.push_back({right, area, estimate, limited});
    }

    auto finalize() && { return std::move(inner).finalize(); }
};

struct recording_builder_factory_t
{
    cache_builder_factory_t inner;
    std::vector<cell_t>& cells;

    auto operator()(scalar_t first_query) const -> recording_builder_t { return {inner(first_query), cells}; }
};

using factory_t = quadrature::antiderivative_factory_t<scalar_t, recording_builder_factory_t>;
using monotone_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t, recording_builder_factory_t>;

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
    {
        points.push_back(domain_end * std::ldexp(static_cast<scalar_t>(rng() >> 11), -53));
    }
    for (auto i = std::numeric_limits<scalar_t>::min_exponent - std::numeric_limits<scalar_t>::digits;
        i <= policy_t::log2_domain_end; i += 5)
    {
        points.push_back(std::ldexp(scalar_t{1}, i));
    }
    for (auto offset : {-2.0, -0.5, -0.25, 0.0, 0.25, 0.5, 2.0})
    {
        points.push_back(profile.center + profile.width * offset);
    }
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
auto query_batch(std::string_view context, std::string_view population, std::string_view name, auto query,
    std::vector<scalar_t> const& points, int_t& evaluations) -> std::vector<std::optional<scalar_t>>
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
        std::cerr << "query failure " << context << ' ' << population << ' ' << name << ' ' << std::hexfloat
                  << failure.coordinate << std::defaultfloat << ' ' << failure.message << '\n';
    }
    return results;
}

auto assess(std::string_view context, std::string_view population, profile_t const& profile, auto const& integral,
    std::vector<cell_t> const& cells, std::vector<scalar_t> const& points, int_t& evaluations) -> void
{
    std::cout << "  population=" << population << '\n';
    auto const areas
        = query_batch(context, population, "prefix", [&](scalar_t x) { return integral(x); }, points, evaluations);
    auto const means = query_batch(
        context, population, "mean", [&](scalar_t x) { return integral.mean_integrand(x); }, points, evaluations);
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
            std::cerr << "residual failure " << context << ' ' << population << " [" << std::hexfloat << left << ','
                      << x << std::defaultfloat << "] " << e.what() << '\n';
        }
    }
    area_error.print("prefix_error");
    normalized_area_error.print("normalized_prefix_error");
    mean_error.print("mean_error");
    residual_error.print("residual_mean_error");
    weighted_error.print("weighted_residual_error");
    std::cout << "  unresolved=" << unresolved << " residual_failures=" << residual_failures << '\n';
}

// Uses the same reference and common query coordinates for either production factory.
template <typename factory_t, typename... refinement_args_t>
auto run_case(profile_t const& profile, std::string_view path, refinement_args_t const&... refinement_args) -> void
{
    auto const context = std::string{profile.name} + " path=" + std::string{path};
    std::cout << context << '\n';
    auto cells = std::vector<cell_t>{};
    auto seeds = std::vector<scalar_t>{};
    if (profile.declared_step) seeds.push_back(profile.center);
    auto evaluations = int_t{};
    auto const integrand = [&](scalar_t x) {
        ++evaluations;
        return profile(x);
    };
    auto const start = clock_t::now();
    auto const factory = factory_t{recording_builder_factory_t{cache_builder_factory_t{}, cells}};
    auto const result = factory(integrand, domain_end, domain_end * policy_t::sensitivity_gain_tolerance,
        refinement_args..., seeds, profile.depth_limit);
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
    assess(context, "common", profile, result.antiderivative, cells, common_queries(profile), evaluations);
    assess(context, "boundaries", profile, result.antiderivative, cells, boundaries, evaluations);
    deduplicate(interiors);
    assess(context, "interiors", profile, result.antiderivative, cells, interiors, evaluations);
}

// A compact C2 perturbation on a sloping background remains strictly monotone.
// With amplitude = radius / (8 * domain_end), the derivative of the perturbation
// is at most 3/4 of the background slope in magnitude.
struct monotone_gap_t
{
    scalar_t center;
    scalar_t radius;

    auto amplitude() const noexcept -> scalar_t { return radius / (8 * domain_end); }

    auto operator()(scalar_t x) const noexcept -> scalar_t
    {
        auto const t = (x - center) / radius;
        auto const background = 1 + x / domain_end;
        if (std::abs(t) >= 1) return background;
        auto const u = 1 - t * t;
        return background + amplitude() * u * u * u;
    }

    // Analytic prefix mean, using a factored primitive that vanishes at the left shoulder.
    auto mean(wide_t x) const noexcept -> wide_t
    {
        auto const background = 1 + x / (2 * domain_end);
        auto const t = (x - static_cast<wide_t>(center)) / radius;
        if (t <= -1) return background;
        auto const u = std::min(t + 1, wide_t{2});
        auto const u2 = u * u;
        auto const primitive = t >= 1 ? wide_t{32} / 35 : u2 * u2 * (2 - 12 * u / 5 + u2 - u2 * u / 7);
        return background + static_cast<wide_t>(amplitude()) * radius * primitive / x;
    }

    // Contribution of the bump alone to the exact mean at its right shoulder.
    auto support_end_mean_contribution() const noexcept -> wide_t
    {
        return static_cast<wide_t>(amplitude()) * radius * (wide_t{32} / 35) / (static_cast<wide_t>(center) + radius);
    }
};

// Derives the fixed challenge geometry from the actual parent and child rule nodes.
auto primary_control_points() -> std::vector<scalar_t>
{
    auto points = std::vector<scalar_t>{0, domain_end};
    auto const probe = [&](scalar_t x) {
        points.push_back(x);
        return 1 + x / domain_end;
    };
    auto const half = domain_end / 2;
    auto const rule = rule_t{};
    for (auto const& interval : {std::pair<scalar_t, scalar_t>{0, domain_end}, {0, half}, {half, domain_end}})
    {
        static_cast<void>(rule.estimate(interval.first, interval.second, probe));
    }
    deduplicate(points);
    return points;
}

// Records only the construction-time evaluations of the production monotone factory.
auto audit_control_points() -> std::vector<scalar_t>
{
    auto points = std::vector<scalar_t>{0, domain_end};
    auto const probe = [&](scalar_t x) {
        points.push_back(x);
        return 1 + x / domain_end;
    };
    auto const factory = production_monotone_factory_t{};
    auto const result = factory(probe, domain_end, domain_end * policy_t::sensitivity_gain_tolerance,
        policy_t::sensitivity_gain_tolerance, policy_t::sensitivity_depth_limit);
    if (result.receipt.refinement_limited) throw std::runtime_error("linear audit control is refinement-limited");
    deduplicate(points);
    return points;
}

// Places the bump inside an observed gap, maximizing the supplied score over all gaps.
auto largest_gap(std::vector<scalar_t> const& points, auto const& score) -> monotone_gap_t
{
    auto result = std::optional<monotone_gap_t>{};
    auto best = wide_t{0};
    for (auto i = std::size_t{1}; i < points.size(); ++i)
    {
        auto const left = points[i - 1];
        auto const right = points[i];
        auto const candidate = monotone_gap_t{std::midpoint(left, right), (right - left) / 4};
        if (!(candidate.radius > 0 && left < candidate.center - candidate.radius
                && candidate.center + candidate.radius < right))
        {
            continue;
        }
        auto const value = score(candidate);
        if (value > best)
        {
            best = value;
            result = candidate;
        }
    }
    if (!result) throw std::runtime_error("no representable blind-gap control");
    return *result;
}

// Measures the historical challenge at the bump center, its right shoulder, the domain end,
// and the off-boundary sixteenths of each accepted cache cell. The boundary population is separate.
template <typename factory_t, typename... refinement_args_t>
auto run_gap_case(std::string_view name, std::string_view path, monotone_gap_t const& profile,
    refinement_args_t const&... refinement_args) -> void
{
    // Emit the case identity before construction so failures can be attributed to the right challenge.
    std::cout << name << " path=" << path << std::flush;
    auto cells = std::vector<cell_t>{};
    auto evaluations = int_t{};
    auto const integrand = [&](scalar_t x) {
        ++evaluations;
        return profile(x);
    };
    auto const factory = factory_t{recording_builder_factory_t{cache_builder_factory_t{}, cells}};
    auto const result = factory(integrand, domain_end, domain_end * policy_t::sensitivity_gain_tolerance,
        refinement_args..., policy_t::sensitivity_depth_limit);
    auto const construction_evaluations = evaluations;
    auto const& receipt = result.receipt;
    if (static_cast<int_t>(cells.size()) != receipt.segment_count)
    {
        throw std::runtime_error("recorded cell count differs from receipt");
    }

    auto queries = std::vector<scalar_t>{profile.center, profile.center + profile.radius, domain_end};
    auto cache_error = wide_t{};
    auto query_error = wide_t{};
    auto worst = scalar_t{};
    auto const mean_error_at = [&](scalar_t x) -> wide_t {
        wide_t const error = fabsq(static_cast<wide_t>(result.antiderivative.mean_integrand(x)) - profile.mean(x));
        if (!std::isfinite(static_cast<scalar_t>(error))) throw std::runtime_error("nonfinite gap probe error");
        return error;
    };
    auto left = scalar_t{};
    for (auto const& cell : cells)
    {
        cache_error = std::max(cache_error, mean_error_at(cell.right));
        for (auto k = int_t{1}; k < 16; ++k)
        {
            queries.push_back(std::lerp(left, cell.right, static_cast<scalar_t>(k) / 16));
        }
        left = cell.right;
    }
    for (auto x : queries)
    {
        if (x <= 0 || x > domain_end) continue;
        auto const actual = mean_error_at(x);
        if (actual > query_error)
        {
            query_error = actual;
            worst = x;
        }
    }
    std::cout << " cells=" << receipt.segment_count << " limited=" << receipt.refinement_limited
              << " cache_mean_error=" << static_cast<scalar_t>(cache_error)
              << " query_mean_error=" << static_cast<scalar_t>(query_error) << " receipt=" << receipt.achieved_error
              << " evaluations=" << construction_evaluations
              << " support_end_mean_contribution=" << static_cast<scalar_t>(profile.support_end_mean_contribution())
              << " center=" << std::hexfloat << profile.center << " radius=" << profile.radius << " worst=" << worst
              << std::defaultfloat << '\n';
}

auto compare_gap_case(std::string_view name, monotone_gap_t const& profile) -> void
{
    run_gap_case<factory_t>(name, "quadrature", profile);
    run_gap_case<monotone_factory_t>(name, "monotone_quadrature", profile, policy_t::sensitivity_gain_tolerance);
}

// Keeps the fixed challenge unchanged when the audit changes: quarter, middle and
// three-quarter locations of each primary gap, each with radius one eighth of that gap.
auto run_gap_sweep() -> int
{
    std::cout << std::setprecision(std::numeric_limits<scalar_t>::max_digits10);
    auto const points = primary_control_points();
    for (auto i = std::size_t{1}; i < points.size(); ++i)
    {
        auto const left = points[i - 1];
        auto const right = points[i];
        auto const radius = (right - left) / 8;
        for (auto const& [fraction, label] :
            {std::pair<scalar_t, std::string_view>{0.25, "left"}, {0.5, "middle"}, {0.75, "right"}})
        {
            auto const center = std::lerp(left, right, fraction);
            if (!(radius > 0 && left < center - radius && center + radius < right)) continue;
            auto name = std::ostringstream{};
            name << "fixed_gap_" << std::hexfloat << left << '_' << label;
            compare_gap_case(name.str(), monotone_gap_t{center, radius});
        }
    }

    auto const by_radius = [](monotone_gap_t const& gap) -> wide_t { return gap.radius; };
    auto const by_mean = [](monotone_gap_t const& gap) -> wide_t { return gap.support_end_mean_contribution(); };
    compare_gap_case("monotone_primary_gap", largest_gap(points, by_radius));

    // Freeze the first production parent-and-gap audit's two blind-gap controls, selected from its linear construction
    // samples by gap width and by concealed mean. Exact hosted coordinates keep the challenge fixed as later
    // audits change; the retargeted controls below instead seek gaps in the current audit.
    compare_gap_case("fixed_audit_gap_control", {0x1.498f19d036034p+5, 0x1.95a095905ee48p+0});
    compare_gap_case("fixed_mean_gap_control", {0x1.3987a8683d134p+4, 0x1.262d92b55f15cp+0});

    auto const audit_points = audit_control_points();
    compare_gap_case("retargeted_audit_gap_control", largest_gap(audit_points, by_radius));
    compare_gap_case("retargeted_mean_gap_control", largest_gap(audit_points, by_mean));
    return EXIT_SUCCESS;
}

auto run() -> int
{
    std::cout << std::setprecision(std::numeric_limits<scalar_t>::max_digits10);
    profile_t const monotone_profiles[] = {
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
    for (auto const& profile : monotone_profiles)
    {
        run_case<factory_t>(profile, "quadrature");
        run_case<monotone_factory_t>(profile, "monotone_quadrature", policy_t::sensitivity_gain_tolerance);
    }

    // The integrand increases and then decreases, so use only the general quadrature path.
    profile_t const nonmonotone_profile{.name = "nonmonotone_polynomial", .linear = 1, .cubic = -1};
    run_case<factory_t>(nonmonotone_profile, "quadrature");
    return EXIT_SUCCESS;
}

} // namespace
} // namespace crv::accuracy

auto main(int argc, char** argv) -> int
{
    try
    {
        if (argc == 1) return crv::accuracy::run();
        if (argc == 2 && std::string_view{argv[1]} == "--gap-sweep") return crv::accuracy::run_gap_sweep();
        std::cerr << "usage: accuracy_quadrature [--gap-sweep]\n";
        return EXIT_FAILURE;
    }
    catch (std::exception const& e)
    {
        std::cerr << "quadrature accuracy analysis failed: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
