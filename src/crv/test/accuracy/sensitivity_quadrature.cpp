// SPDX-License-Identifier: MIT

/// \file
/// \brief measures production sensitivity quadrature against an independent reference
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/model/curves/log_normal.hpp>
#include <crv/model/curves/smooth_gain.hpp>
#include <crv/model/curves/synchronous.hpp>
#include <crv/model/curves/traits.hpp>
#include <crv/model/shaping/construction/common_output_builder.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/construction/evaluation_noise_allowance.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/float128/float128.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <format>
#include <functional>
#include <initializer_list>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <numbers>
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
using monotone_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;

constexpr auto domain_end = scalar_t{policy_t::domain_end};
constexpr auto tolerance = policy_t::sensitivity_gain_tolerance;

// ====================================================================================================================
// Profiles
// ====================================================================================================================

// Pairs a production curve with an independent wide evaluation of the same function.
//
// The wide evaluation keeps the constants that the production evaluator rounds, so their difference is rounding error,
// not a slightly different curve.
struct profile_t
{
    std::string name;
    std::function<scalar_t(scalar_t)> value;
    std::function<wide_t(wide_t)> wide_value;
    std::vector<scalar_t> critical_points;

    // center and rate of the curve's transition in log x, used to place reference panels and queries
    wide_t log_center;
    wide_t log_rate;
};

// satisfies the curve interface that quadrature uses
struct integrand_t
{
    std::function<scalar_t(scalar_t)> const* value;
    int_t* evaluations;

    auto operator()(scalar_t x) const -> scalar_t
    {
        ++*evaluations;
        return (*value)(x);
    }
};

// output shaping applied to a base curve
struct shaping_t
{
    scalar_t scale = 1;
    std::optional<scalar_t> fixed_height{};
};

template <typename curve_t>
auto make_profile(std::string name, typename curve_t::config_t const& config, shaping_t const& shaping,
    std::function<wide_t(wide_t)> wide_curve, wide_t log_center, wide_t log_rate) -> profile_t
{
    using evaluator_t = curve_t::template evaluator_t<scalar_t>;
    using builder_t = shaping::construction::common_output_builder_t<scalar_t>;

    auto common = model::common_curve_config_t{};
    common.scale.output.value(shaping.scale);
    if (shaping.fixed_height)
    {
        common.anchor.mode.value(model::anchor_mode_t::fixed);
        common.anchor.height.value(*shaping.fixed_height);
    }

    auto shaped = builder_t{.negative_output_tolerance = policy_t::spline_gain_tolerance}(
        shaping::curve_evaluator_t<evaluator_t>{evaluator_t{model::curves::to_params<scalar_t>(config)}}, common,
        domain_end);
    if (!shaped) throw std::runtime_error("cannot shape " + name);
    auto const curve = std::move(*shaped);

    name += std::format(" scale={}", shaping.scale);
    auto source_level = wide_t{};
    auto height = wide_t{};
    if (shaping.fixed_height)
    {
        name += std::format(" fixed={}", *shaping.fixed_height);
        source_level = shaping.scale * evaluator_t{model::curves::to_params<scalar_t>(config)}(scalar_t{0});
        height = *shaping.fixed_height;
    }

    auto critical_points = curve.critical_points();
    std::erase_if(critical_points, [](scalar_t x) { return !(0 < x && x < domain_end); });

    return {
        .name = std::move(name),
        .value = [curve](scalar_t x) { return curve(x); },
        .wide_value
        = [scale = static_cast<wide_t>(shaping.scale), source_level, height, wide_curve = std::move(wide_curve)](
              wide_t x) { return scale * wide_curve(x) - source_level + height; },
        .critical_points = std::move(critical_points),
        .log_center = log_center,
        .log_rate = log_rate,
    };
}

using synchronous_params_t = model::curves::synchronous_t::params_t<scalar_t>;

auto make_synchronous(synchronous_params_t const& params, shaping_t const& shaping = {}) -> profile_t
{
    auto config = model::curves::synchronous_t::config_t{};
    config.motivity.value(params.motivity);
    config.gamma.value(params.gamma);
    config.smooth.value(params.smooth);
    config.sync_speed.value(params.sync_speed);

    auto const log_motivity = std::log(params.motivity);
    auto const log_center = std::log(params.sync_speed);
    auto const rate = params.gamma / log_motivity;
    auto const k = scalar_t{0.5} / params.smooth;
    auto const r = 1 / k;
    auto const cusp = std::pow(3 * std::numeric_limits<scalar_t>::epsilon() / (log_motivity * r), 1 / (1 + 2 * k));

    auto const curve = [=](wide_t x) -> wide_t {
        if (x == 0) return 1 / static_cast<wide_t>(params.motivity);
        wide_t const distance = logq(x) - log_center;
        wide_t const u = rate * distance;
        if (fabsq(u) <= cusp) return expq(params.gamma * distance);
        wide_t const exponent = log_motivity * powq(tanhq(powq(fabsq(u), k)), r);
        return expq(u < 0 ? -exponent : exponent);
    };

    return make_profile<model::curves::synchronous_t>(
        std::format("synchronous motivity={} gamma={} smooth={} sync={}", params.motivity, params.gamma, params.smooth,
            params.sync_speed),
        config, shaping, curve, log_center, rate);
}

using smooth_gain_params_t = model::curves::smooth_gain_t::params_t<scalar_t>;

auto make_smooth_gain(smooth_gain_params_t const& params, shaping_t const& shaping = {}) -> profile_t
{
    auto config = model::curves::smooth_gain_t::config_t{};
    config.g_t.value(params.g_t);
    config.g_f.value(params.g_f);
    config.v_50.value(params.v_50);
    config.elasticity.value(params.elasticity);

    auto const log_gain = std::log(params.g_t);
    auto const log_gain_delta = std::log(params.g_f) - log_gain;
    auto const log_center = std::log(params.v_50);
    auto const rate = 4 * params.elasticity / log_gain_delta;

    auto const curve = [=](wide_t x) -> wide_t {
        if (x == 0) return params.g_t;
        wide_t const logit = rate * (logq(x) - log_center);
        wide_t const transition = logit >= 0 ? 1 / (1 + expq(-logit)) : expq(logit) / (1 + expq(logit));
        return expq(log_gain + log_gain_delta * transition);
    };

    return make_profile<model::curves::smooth_gain_t>(std::format("smooth_gain g_t={} g_f={} v_50={} elasticity={}",
                                                          params.g_t, params.g_f, params.v_50, params.elasticity),
        config, shaping, curve, log_center, rate);
}

// authored parameters
//
// Unlike the other curves, log_normal_t::params_t replaces the last two with values derived from them.
struct log_normal_params_t
{
    scalar_t baseline;
    scalar_t limit;
    scalar_t accel_peak;
    scalar_t max_accel;
};

auto make_log_normal(log_normal_params_t const& params, shaping_t const& shaping = {}) -> profile_t
{
    using curve_t = model::curves::log_normal_t;
    auto config = curve_t::config_t{};
    config.baseline.value(params.baseline);
    config.limit.value(params.limit);
    config.accel_peak.value(params.accel_peak);
    config.max_accel.value(params.max_accel);

    auto const derived = model::curves::to_params<scalar_t>(config);
    auto const height = derived.limit - derived.baseline;
    auto const rate = 1 / (derived.sigma * std::numbers::sqrt2_v<scalar_t>);

    auto const curve = [=](wide_t x) -> wide_t {
        if (x < curve_t::evaluator_t<scalar_t>::x_origin_saturation_threshold) return derived.baseline;
        wide_t const z = (logq(x) - derived.mu) * rate;
        return height * (erfcq(-z) / 2) + derived.baseline;
    };

    return make_profile<curve_t>(std::format("log_normal baseline={} limit={} accel_peak={} max_accel={}",
                                     params.baseline, params.limit, params.accel_peak, params.max_accel),
        config, shaping, curve, derived.mu, rate);
}

// profiles that exposed earlier defects, reported individually
auto named_profiles() -> std::vector<profile_t>
{
    return {
        // hidden features near a cusp or a steep onset
        make_synchronous({1.5, 1000, 0.5, 5}),
        make_synchronous({1.5, 1, 0.5, 0.001}),
        make_synchronous({1000, 1000, 0.5, 5}),
        make_synchronous({1000, 1000, 0.0625, 200}),
        make_smooth_gain({2.0 / 3, 1.5, 0.001, 1}),
        make_smooth_gain({2.0 / 3, 1.5, 0.001, 1000}),

        // noise on a steep interval mistaken for unresolved shape
        make_synchronous({1000, 1000, 0.0625, 200}, {.scale = 3}),
        make_smooth_gain({10, 1000, 200, 1000}, {.scale = 100}),
        make_log_normal({0, 1000, 5, 1000}, {.scale = 100}),

        // slow approach to the origin
        make_synchronous({1000, 1, 0.5, 5}),
        make_synchronous({1.5, 0.001, 0.5, 5}),
        make_synchronous({1.5, 1, 1, 5}),
        make_smooth_gain({0.2, 5, 0.5, 0.5}),
    };
}

// Spans the authored parameter ranges. The wide corpus samples most parameters more densely, for a longer run.
auto corpus(bool wide) -> std::vector<profile_t>
{
    using values_t = std::vector<scalar_t>;
    auto const pick = [wide](values_t dense, values_t sparse) { return wide ? std::move(dense) : std::move(sparse); };
    auto const scales = pick({1, 3, 10, 30, 100, 300, 1000}, {1, 10, 1000});

    auto const motivities = pick({1.01, 1.5, 3, 10, 30, 100, 1000}, {1.5, 30, 1000});
    auto const gammas = pick({0.001, 0.1, 0.5, 1, 2, 5, 10, 100, 1000}, {0.1, 1, 10, 1000});
    auto const smooths = values_t{0.0625, 0.5, 1};
    auto const sync_speeds = pick({0.001, 0.1, 5, 50, 200, 1000}, {0.001, 5, 200});

    auto const g_ts = pick({0.001, 0.2, 1, 10, 500}, {0.2, 500});
    auto const gain_ratios = values_t{1.5, 25, 1000};
    auto const v_50s = values_t{0.001, 0.5, 5, 200};
    auto const elasticities = pick({0.01, 0.1, 0.5, 1, 3, 10, 100, 1000}, {0.1, 1, 1000});

    auto const baselines = values_t{0, 2.0 / 3, 500};
    auto const limits = values_t{1.5, 30, 1000};
    auto const accel_peaks = values_t{0.001, 5, 50, 250};
    auto const max_accels = pick({0.0001, 0.01, 0.2, 1, 10, 100, 1000}, {0.2, 10, 1000});

    auto result = std::vector<profile_t>{};

    // every third or second profile is repeated with a fixed anchor, which cancels its value at the origin
    auto index = std::size_t{};
    auto const append = [&](auto const& make, auto const& params, scalar_t scale) {
        result.push_back(make(params, shaping_t{.scale = scale}));
        if (index % (wide ? 3 : 2) == 0)
        {
            result.push_back(make(params, shaping_t{.scale = scale, .fixed_height = index % 4 == 0 ? 1 : 0}));
        }
        ++index;
    };

    for (auto const scale : scales)
    {
        for (auto const motivity : motivities)
        {
            for (auto const gamma : gammas)
            {
                for (auto const smooth : smooths)
                {
                    for (auto const sync_speed : sync_speeds)
                    {
                        append(make_synchronous, synchronous_params_t{motivity, gamma, smooth, sync_speed}, scale);
                    }
                }
            }
        }

        for (auto const g_t : g_ts)
        {
            for (auto const gain_ratio : gain_ratios)
            {
                for (auto const v_50 : v_50s)
                {
                    for (auto const elasticity : elasticities)
                    {
                        if (g_t * gain_ratio > 1000) continue;
                        append(make_smooth_gain, smooth_gain_params_t{g_t, g_t * gain_ratio, v_50, elasticity}, scale);
                    }
                }
            }
        }

        for (auto const baseline : baselines)
        {
            for (auto const limit : limits)
            {
                for (auto const accel_peak : accel_peaks)
                {
                    for (auto const max_accel : max_accels)
                    {
                        if (limit <= baseline) continue;
                        append(make_log_normal, log_normal_params_t{baseline, limit, accel_peak, max_accel}, scale);
                    }
                }
            }
        }
    }
    return result;
}

// ====================================================================================================================
// Reference
// ====================================================================================================================

// integrates the wide curve independently of the production rule and partition
//
// With t = x * e^-s, the mean over [0, x] is the integral of e^-s * f(x * e^-s) over s in [0, inf). Panels in log x are
// split around the curve's transition, and each uses the tanh-sinh rule. The step is part of the result's accuracy: at
// 1/8, errors on steep curves reach 5e-8. step_change() measures what remains at the default step.
struct reference_t
{
    static constexpr auto default_step = wide_t{1} / 32;

    // weight of the omitted tail relative to the mean of a bounded curve is e^-75
    static constexpr auto log_extent = wide_t{75};

    profile_t const* profile;

    auto mean(scalar_t x, wide_t step = default_step) const -> wide_t
    {
        wide_t const last = logq(x);
        auto bounds = panel_bounds(last);
        auto result = wide_t{};
        for (auto i = std::size_t{1}; i < bounds.size(); ++i)
        {
            result += panel(bounds[i - 1], bounds[i], step) * expq(bounds[i] - last);
        }
        return result;
    }

    // measures the change from halving the step
    auto step_change(scalar_t x) const -> scalar_t
    {
        return static_cast<scalar_t>(fabsq(mean(x) - mean(x, default_step / 2)));
    }

private:
    auto panel_bounds(wide_t last) const -> std::vector<wide_t>
    {
        auto bounds = std::vector<wide_t>{last - log_extent, last, profile->log_center};
        for (auto exponent = -3; exponent <= 3; ++exponent)
        {
            auto const distance = ldexpq(1 / profile->log_rate, exponent);
            bounds.push_back(profile->log_center - distance);
            bounds.push_back(profile->log_center + distance);
        }
        for (auto distance = wide_t{1}; distance < log_extent; distance *= 3) bounds.push_back(last - distance);

        std::erase_if(bounds, [&](wide_t bound) { return !(last - log_extent <= bound && bound <= last); });
        std::ranges::sort(bounds);
        bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
        return bounds;
    }

    // integrates f(e^l) * e^(l - right) over [left, right]
    auto panel(wide_t left, wide_t right, wide_t step) const -> wide_t
    {
        auto const half_width = (right - left) / 2;
        auto const center = (right + left) / 2;
        auto const count = static_cast<int_t>(wide_t{5.2} / step);
        auto sum = wide_t{};
        for (auto i = -count; i <= count; ++i)
        {
            wide_t const t = i * step;
            wide_t const argument = M_PI_2q * sinhq(t);
            wide_t const cosh_argument = coshq(argument);

            // measure from the nearer bound to keep nodes distinct from it
            wide_t const distance = half_width * expq(-fabsq(argument)) / cosh_argument;
            wide_t const node = i < 0 ? left + distance : i > 0 ? right - distance : center;
            if (node <= left || right <= node) continue;

            wide_t const weight = half_width * M_PI_2q * coshq(t) / (cosh_argument * cosh_argument);
            sum += profile->wide_value(expq(node)) * expq(node - right) * weight;
        }
        return sum * step;
    }
};

// ====================================================================================================================
// Construction
// ====================================================================================================================

struct cell_t
{
    scalar_t right;
    bool limited;
};

using cache_builder_factory_t = monotone_factory_t::cache_builder_factory_t;

// records accepted cells while forwarding all cache behavior to the real builder
struct recording_builder_t
{
    cache_builder_factory_t::builder_t inner;
    std::vector<cell_t>* cells;

    auto append(scalar_t right, scalar_t area, scalar_t estimate, bool limited) -> void
    {
        inner.append(right, area, estimate, limited);
        cells->push_back({right, limited});
    }

    auto finalize() && { return std::move(inner).finalize(); }
};

struct recording_builder_factory_t
{
    cache_builder_factory_t inner;
    std::vector<cell_t>* cells;

    auto operator()(scalar_t first_query) const -> recording_builder_t { return {inner(first_query), cells}; }
};

using recording_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t, recording_builder_factory_t>;
using target_builder_t = spline::monotone_sensitivity_curve_target_builder_t<recording_factory_t>;

// composes the sensitivity target as configuration::compiler_t does, apart from recording
auto make_target_builder(std::vector<cell_t>& cells) -> target_builder_t
{
    return {
        .build_antiderivative = recording_factory_t{recording_builder_factory_t{{}, &cells}},
        .gain_tolerance = tolerance,
        .first_query = policy_t::sensitivity_first_query,
        .depth_limit = policy_t::sensitivity_depth_limit,
    };
}

enum class outcome_t
{
    converged,
    limited,
    exhausted,
};

constexpr auto outcome_name(outcome_t outcome) -> std::string_view
{
    switch (outcome)
    {
        case outcome_t::converged: return "converged";
        case outcome_t::limited: return "limited";
        case outcome_t::exhausted: return "exhausted";
    }
    std::unreachable();
}

// ====================================================================================================================
// Measurement
// ====================================================================================================================

// error at one query, relative to what the production tolerances allow there
struct query_error_t
{
    scalar_t x{};
    scalar_t error{};
    scalar_t relative{};

    auto keep_worse(query_error_t const& other) -> void
    {
        if (other.relative > relative) *this = other;
    }
};

struct measurement_t
{
    outcome_t outcome;
    int_t evaluations;
    std::vector<cell_t> cells;

    // each bisection replaces one interval of the initial partition with two
    int_t assessments;

    // measured only for a converged profile
    query_error_t worst{};
    scalar_t reference_change{};
};

// The error allowed by design is the requested tolerance or the integrand's estimated noise, whichever is larger.
auto allowed_error(profile_t const& profile, scalar_t x) -> scalar_t
{
    constexpr auto margin = quadrature::construction::evaluation_noise_allowance_t<scalar_t>::relative_margin;
    auto const value = profile.value(x);
    return std::max(tolerance, margin * (std::abs(value) + std::abs(value - profile.value(0))));
}

// Queries the cached boundaries nearest the transition, where errors concentrate, and fixed or transition-relative
// speeds between boundaries.
auto select_queries(profile_t const& profile, std::vector<cell_t> const& cells) -> std::vector<scalar_t>
{
    constexpr auto first_query = policy_t::sensitivity_first_query;
    auto const center = static_cast<scalar_t>(expq(profile.log_center));
    auto const width = 1 / static_cast<scalar_t>(profile.log_rate);

    auto queries = std::vector<scalar_t>{};
    for (auto const& cell : cells)
    {
        if (first_query <= cell.right) queries.push_back(cell.right);
    }
    std::ranges::sort(queries, {}, [=](scalar_t x) { return std::abs(x - center); });
    if (queries.size() > 3) queries.resize(3);

    for (auto const x : {first_query, 0x1p-40, 0x1p-26, 1e-3, 1.0, 120.0, center * std::exp(-0.3 * width),
             center * std::exp(0.4 * width), domain_end})
    {
        if (first_query <= x && x <= domain_end) queries.push_back(x);
    }
    return queries;
}

auto measure(profile_t const& profile, bool compare_reference) -> measurement_t
{
    auto cells = std::vector<cell_t>{};
    auto evaluations = int_t{};
    try
    {
        auto const result = make_target_builder(cells)(
            integrand_t{&profile.value, &evaluations}, domain_end, profile.critical_points);
        auto const partition_count = std::ssize(profile.critical_points) + 1;
        auto measurement = measurement_t{
            .outcome = result.refinement_limited ? outcome_t::limited : outcome_t::converged,
            .evaluations = evaluations,
            .cells = std::move(cells),
            .assessments = 0,
        };
        measurement.assessments = 2 * std::ssize(measurement.cells) - partition_count;
        if (!compare_reference || measurement.outcome != outcome_t::converged) return measurement;

        auto const reference = reference_t{&profile};
        for (auto const x : select_queries(profile, measurement.cells))
        {
            auto const error = static_cast<scalar_t>(fabsq(result.target.gain(x) - reference.mean(x)));
            if (!std::isfinite(error)) throw std::runtime_error(profile.name + ": error is not finite");
            measurement.worst.keep_worse({.x = x, .error = error, .relative = error / allowed_error(profile, x)});
        }
        measurement.reference_change
            = reference.step_change(measurement.worst.x) / allowed_error(profile, measurement.worst.x);
        return measurement;
    }
    catch (quadrature::adaptive_exception_t<scalar_t> const& exception)
    {
        if (exception.diagnostic().reason != quadrature::adaptive_error_reason_t::assessment_budget_exhausted) throw;
        return {
            .outcome = outcome_t::exhausted, .evaluations = evaluations, .cells = std::move(cells), .assessments = 0};
    }
}

// accumulates a population and remembers its worst members
class summary_t
{
public:
    auto add(profile_t const& profile, measurement_t const& measurement, bool compared) -> void
    {
        ++outcomes_[static_cast<std::size_t>(measurement.outcome)];
        if (measurement.outcome != outcome_t::converged)
        {
            if (std::ssize(unresolved_) < max_listed) unresolved_.push_back(profile.name);
            return;
        }

        max_assessments_ = std::max(max_assessments_, measurement.assessments);
        max_evaluations_ = std::max(max_evaluations_, measurement.evaluations);
        if (!compared) return;

        ++compared_;
        if (measurement.worst.relative > 1) ++above_allowed_;
        if (measurement.worst.relative > worst_.relative)
        {
            worst_ = measurement.worst;
            worst_name_ = profile.name;
        }
        reference_change_ = std::max(reference_change_, measurement.reference_change);
    }

    auto print(std::string_view population) const -> void
    {
        std::cout << population << " converged=" << count(outcome_t::converged)
                  << " limited=" << count(outcome_t::limited) << " exhausted=" << count(outcome_t::exhausted)
                  << " max_assessments=" << max_assessments_ << " max_evaluations=" << max_evaluations_ << '\n'
                  << "  compared=" << compared_ << " above_allowed=" << above_allowed_
                  << " worst_error_over_allowed=" << worst_.relative << " error=" << worst_.error << " x=" << worst_.x
                  << " profile=\"" << worst_name_ << "\"\n"
                  << "  reference_step_change_over_allowed=" << reference_change_ << '\n';
        for (auto const& name : unresolved_) std::cout << "  unresolved=\"" << name << "\"\n";
    }

    // the reference must be much more accurate than what it judges
    auto passed() const -> bool { return above_allowed_ == 0 && reference_change_ < scalar_t{1e-3}; }

private:
    static constexpr auto max_listed = int_t{16};

    auto count(outcome_t outcome) const -> int_t { return outcomes_[static_cast<std::size_t>(outcome)]; }

    std::array<int_t, 3> outcomes_{};
    std::vector<std::string> unresolved_;
    int_t max_assessments_{};
    int_t max_evaluations_{};
    int_t compared_{};
    int_t above_allowed_{};
    query_error_t worst_{};
    std::string worst_name_;
    scalar_t reference_change_{};
};

auto run_named() -> bool
{
    auto summary = summary_t{};
    for (auto const& profile : named_profiles())
    {
        auto const measurement = measure(profile, true);
        summary.add(profile, measurement, true);
        std::cout << profile.name << ' ' << outcome_name(measurement.outcome) << " cells=" << measurement.cells.size()
                  << " evaluations=" << measurement.evaluations;
        if (measurement.outcome == outcome_t::converged)
        {
            std::cout << " error=" << measurement.worst.error << " error_over_allowed=" << measurement.worst.relative
                      << " x=" << measurement.worst.x;
        }
        std::cout << '\n';
    }
    summary.print("named");
    return summary.passed();
}

auto run_corpus(bool wide) -> bool
{
    // The wide reference dominates the running time, so it samples the wide corpus.
    auto const reference_stride = std::size_t{wide ? 16u : 1u};
    auto summary = summary_t{};
    auto const profiles = corpus(wide);
    for (auto i = std::size_t{}; i < profiles.size(); ++i)
    {
        auto const compared = i % reference_stride == 0;
        summary.add(profiles[i], measure(profiles[i], compared), compared);
    }
    summary.print(wide ? "wide_corpus" : "corpus");
    return summary.passed();
}

// ====================================================================================================================
// Hidden Features
// ====================================================================================================================

// monotone background with a closed-form mean
struct background_t
{
    std::string_view name;
    scalar_t top;
    std::function<wide_t(wide_t)> value;
    std::function<wide_t(wide_t)> mean;
};

auto backgrounds() -> std::vector<background_t>
{
    auto const saturating = [](wide_t top) {
        return std::pair{std::function<wide_t(wide_t)>{[=](wide_t x) -> wide_t { return top * x / (x + 20); }},
            std::function<wide_t(wide_t)>{[=](wide_t x) -> wide_t { return top * (1 - 20 * log1pq(x / 20) / x); }}};
    };
    auto const [ordinary_value, ordinary_mean] = saturating(1e3);
    auto const [large_value, large_mean] = saturating(1e6);
    return {
        {"flat", 1, [](wide_t) -> wide_t { return 1; }, [](wide_t) -> wide_t { return 1; }},
        {"linear", 1000, [](wide_t x) -> wide_t { return 1 + x * 999 / 256; },
            [](wide_t x) -> wide_t { return 1 + x * 999 / 512; }},
        {"saturating_1e3", 1e3, ordinary_value, ordinary_mean},
        {"saturating_1e6", 1e6, large_value, large_mean},
    };
}

// smooth monotone step that sampling can overlook
struct feature_t
{
    scalar_t height;
    scalar_t center;
    scalar_t width;

    auto operator()(scalar_t x) const -> scalar_t { return height * (0.5 + 0.5 * std::tanh((x - center) / width)); }

    auto mean(wide_t x) const -> wide_t
    {
        auto const log_cosh = [](wide_t t) -> wide_t {
            wide_t const magnitude = fabsq(t);
            return magnitude + log1pq(expq(-2 * magnitude)) - M_LN2q;
        };
        wide_t const center_offset = center;
        wide_t const rise = log_cosh((x - center_offset) / width) - log_cosh(-center_offset / width);
        return height * (1 + width * rise / x) / 2;
    }
};

// Counts features that converge with more than the allowed error. A finite set of samples can always miss some, so
// this describes the audits instead of judging them. The generic path shows what the audits add.
auto run_hidden_features() -> void
{
    static constexpr auto count = 400;
    auto rng = std::mt19937_64{1729};
    auto log2_center = std::uniform_real_distribution<scalar_t>{-6, 7.9};
    auto log2_width = std::uniform_real_distribution<scalar_t>{-22, -3};
    auto const generic_factory = quadrature::antiderivative_factory_t<scalar_t>{};
    auto const monotone_factory = monotone_factory_t{};
    for (auto const& background : backgrounds())
    {
        for (auto const relative_height : {1e-12, 1e-9, 1e-6, 1e-3})
        {
            auto generic_missed = int_t{};
            auto monotone_missed = int_t{};
            auto monotone_failed = int_t{};
            auto const allowed = std::max(tolerance, std::numeric_limits<scalar_t>::epsilon() * 128 * background.top);
            for (auto i = 0; i < count; ++i)
            {
                auto const center = std::exp2(log2_center(rng));
                auto const feature
                    = feature_t{relative_height * background.top, center, center * std::exp2(log2_width(rng))};
                auto const integrand
                    = [&](scalar_t x) { return static_cast<scalar_t>(background.value(x)) + feature(x); };
                auto const misses = [&](auto const& result) {
                    if (result.receipt.refinement_limited) return false;
                    return std::ranges::any_of(
                        std::initializer_list<scalar_t>{0.9 * center, center, 1.01 * center, 1.3 * center, domain_end},
                        [&](scalar_t x) {
                            if (x > domain_end) return false;
                            auto const expected = background.mean(x) + feature.mean(x);
                            return fabsq(result.antiderivative.mean_integrand(x) - expected) > allowed;
                        });
                };

                if (misses(generic_factory(integrand, domain_end, domain_end * tolerance))) ++generic_missed;
                try
                {
                    auto const result = monotone_factory(integrand, domain_end, domain_end * tolerance, tolerance);
                    if (result.receipt.refinement_limited) ++monotone_failed;
                    if (misses(result)) ++monotone_missed;
                }
                catch (quadrature::adaptive_exception_t<scalar_t> const& exception)
                {
                    if (exception.diagnostic().reason
                        != quadrature::adaptive_error_reason_t::assessment_budget_exhausted)
                    {
                        throw;
                    }
                    ++monotone_failed;
                }
            }
            std::cout << "hidden_features background=" << background.name << " relative_height=" << relative_height
                      << " count=" << count << " quadrature_missed=" << generic_missed
                      << " monotone_quadrature_missed=" << monotone_missed
                      << " monotone_quadrature_failed=" << monotone_failed << '\n';
        }
    }
}

auto run(bool wide) -> int
{
    std::cout << std::setprecision(3);
    auto const named_passed = run_named();
    auto const corpus_passed = run_corpus(wide);
    run_hidden_features();
    if (named_passed && corpus_passed) return EXIT_SUCCESS;
    std::cerr << "a converged profile exceeds its allowed error, or the reference has not converged\n";
    return EXIT_FAILURE;
}

} // namespace
} // namespace crv::accuracy

auto main(int argc, char** argv) -> int
{
    try
    {
        if (argc == 1) return crv::accuracy::run(false);
        if (argc == 2 && std::string_view{argv[1]} == "--wide") return crv::accuracy::run(true);
        std::cerr << "usage: accuracy_sensitivity_quadrature [--wide]\n";
        return EXIT_FAILURE;
    }
    catch (std::exception const& e)
    {
        std::cerr << "sensitivity quadrature accuracy analysis failed: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
