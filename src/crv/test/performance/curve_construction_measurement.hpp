// SPDX-License-Identifier: MIT

/// \file
/// \brief times the production gain compiler, stage by stage
///
/// The graph here repeats the ones that target_composition_t and pipeline::configuration::compiler_t assemble. Each
/// dependency is wrapped in a timer where the target builder or the gain compiler accepts it, so every component
/// between 2 timestamps is the production one, and so is the order that they run in. verify_production_graph() fails if
/// the copy stops producing what the originals do.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/authored_parameter.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/config.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/performance/latency_summary.hpp>
#include <crv/test/performance/performance.hpp>
#include <crv/test/performance/stage_recorder.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <exception>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace crv::performance {

using interpretation_t = curves::curve_interpretation_t;

// --------------------------------------------------------------------------------------------------------------------
// results
// --------------------------------------------------------------------------------------------------------------------

struct measurement_settings_t
{
    int_t warmup_count = 3;
    int_t sample_count = 21;

    // Limits all constructions of one case. It is checked between them, so it cannot interrupt one. That is enough,
    // because the assessment limit and the segment budget bound each construction.
    duration_t time_limit = std::chrono::seconds{10};
};

enum class construction_outcome_t : uint8_t
{
    within_tolerance,
    tolerance_missed, // a spline was built, but the integration or the fit exceeds the production tolerance
    failed,
    timed_out, // the time limit passed before every construction ran
};

/// measurements of one case in one interpretation
///
/// Only a completed case has latency summaries. A failed construction is attempted once, without a warmup, and has a
/// time to failure instead. A case that times out has only a diagnostic.
struct case_report_t
{
    construction_outcome_t outcome;
    std::string diagnostic{}; // describes a miss, a failure, or a timeout

    std::array<latency_summary_t, construction_stage_count> stages{};
    latency_summary_t through_target{};
    latency_summary_t total{};
    latency_summary_t evaluation{}; // one batch of evaluations; not part of the total

    std::optional<construction_stage_t> failed_stage{};
    duration_t time_to_failure{};
    std::optional<duration_t> time_to_target{}; // present if the target was complete before the failure

    constexpr auto completed() const noexcept -> bool
    {
        using enum construction_outcome_t;
        return outcome == within_tolerance || outcome == tolerance_missed;
    }

    int_t quadrature_segment_count = 0; // zero for a gain, which is not integrated
    int_t spline_segment_count = 0;
    float_t max_spline_error = 0;

    constexpr auto operator[](construction_stage_t stage) const noexcept -> latency_summary_t const&
    {
        return stages[static_cast<std::size_t>(stage)];
    }
};

// --------------------------------------------------------------------------------------------------------------------
// diagnostics
// --------------------------------------------------------------------------------------------------------------------

/// names a component that rejected the parameters of an injected curve
struct injected_curve_error_t
{
    std::string_view component;
    int_t reason; // underlying value of the component's own error

    constexpr auto operator==(injected_curve_error_t const&) const noexcept -> bool = default;
};

namespace detail {

template <typename type_t> inline constexpr auto is_variant = false;
template <typename... types_t> inline constexpr auto is_variant<std::variant<types_t...>> = true;

} // namespace detail

inline auto describe(injected_curve_error_t const& error) -> std::string
{
    return std::format("{} rejected its parameters with error {}", error.component, error.reason);
}

inline auto describe(curves::authored_parameter_error_t const& error) -> std::string
{
    return std::format("authored parameter {} cannot be used", error.parameter);
}

inline auto describe(model::construction::curve_admission_error_t error) -> std::string
{
    return std::format("curve_admission_error_t {}", static_cast<int_t>(error));
}

inline auto describe(model::construction::common_input_error_t error) -> std::string
{
    return std::format("common_input_error_t {}", static_cast<int_t>(error));
}

inline auto describe(model::construction::common_output_error_t error) -> std::string
{
    return std::format("common_output_error_t {}", static_cast<int_t>(error));
}

template <typename x_t> auto describe(spline::spline_construction_error_t<x_t> const& error) -> std::string
{
    return std::format("spline_construction_error_t {} on [{}, {}]", static_cast<int_t>(error.reason),
        from_fixed<float_t>(error.left), from_fixed<float_t>(error.right));
}

template <typename error_t>
    requires std::is_enum_v<error_t>
auto describe(error_t error) -> std::string
{
    return std::format("curve parameter error {}", static_cast<int_t>(error));
}

/// describes any alternative of a compilation error, including a nested variant
template <typename error_t>
    requires detail::is_variant<error_t> || requires(error_t const& error) { diagnostic_message(error); }
auto describe(error_t const& error) -> std::string
{
    if constexpr (detail::is_variant<error_t>)
    {
        return std::visit([](auto const& alternative) { return describe(alternative); }, error);
    }
    else return diagnostic_message(error);
}

// --------------------------------------------------------------------------------------------------------------------
// construction graph
// --------------------------------------------------------------------------------------------------------------------

struct steady_clock_t
{
    auto operator()() const noexcept -> duration_t { return std::chrono::steady_clock::now().time_since_epoch(); }
};

/// times the evaluation of a completed target
///
/// This consumes targets directly, as a preview does, so no spline is involved.
///
/// A preview draws gain, differential sensitivity, and transfer elasticity. All 3 follow from one transfer jet: T/x,
/// T', and x*T'/T. The coordinates use the preview's half-step lattice over the whole mapped domain, with about one
/// sample for each pixel of a graph.
template <std::floating_point t_scalar_t> struct target_probe_t
{
    using scalar_t = t_scalar_t;

    static constexpr auto evaluation_count = int_t{1024};

    struct observation_t
    {
        latency_summary_t latency{};
        int_t quadrature_segment_count = 0;
    };

    measurement_settings_t settings;

    template <typename interpreted_target_t>
    auto operator()(interpreted_target_t const& interpreted) const -> observation_t
    {
        auto const& target = interpreted.target;
        auto result = observation_t{};
        if constexpr (requires { target.antiderivative.segment_count(); })
        {
            result.quadrature_segment_count = target.antiderivative.segment_count();
        }

        auto const clock = steady_clock_t{};
        auto samples = std::vector<duration_t>{};
        for (auto iteration = -settings.warmup_count; iteration < settings.sample_count; ++iteration)
        {
            auto const begin = clock();
            evaluate(target, interpreted.domain_end);
            auto const end = clock();
            if (iteration >= 0) samples.push_back(end - begin);
        }
        result.latency = summarize_latency(std::move(samples));
        return result;
    }

private:
    static auto evaluate(auto const& target, scalar_t domain_end) -> void
    {
        auto const step = domain_end / scalar_t{evaluation_count};
        for (auto index = int_t{0}; index < evaluation_count; ++index)
        {
            auto const x = step * (static_cast<scalar_t>(index) + scalar_t{0.5});
            do_not_optimize(target.transfer(jet_t<scalar_t>{x, scalar_t{1}}));
        }
    }
};

/// assembles production gain compilers around a curve factory
///
/// The curve factory is the only substitution. It is the production one for registered curves, and otherwise it creates
/// a curve that no authored config can describe yet.
template <typename t_curve_factory_t> struct construction_graph_t
{
    using curve_factory_t = t_curve_factory_t;

    using policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = policy_t::scalar_t;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using curve_admitter_t = model::construction::curve_admitter_t;
    using input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using output_builder_t = model::construction::common_output_builder_t<scalar_t>;
    using critical_point_builder_t
        = model::construction::critical_point_builder_t<scalar_t, antiderivative_factory_t::default_rule_t>;
    using gain_target_builder_t = target::gain_curve_target_builder_t;
    using sensitivity_target_builder_t = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using spline_factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;

    using recorder_t = stage_recorder_t<steady_clock_t>;
    using stage_t = construction_stage_t;
    using curve_builder_t = model::construction::authored_curve_builder_t<scalar_t, curve_admitter_t,
        timed_fallible_operation_t<curve_factory_t, recorder_t, stage_t::curve>,
        timed_fallible_operation_t<input_builder_t, recorder_t, stage_t::curve>,
        timed_fallible_operation_t<output_builder_t, recorder_t, stage_t::curve>>;
    using target_builder_t = model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t,
        timed_operation_t<critical_point_builder_t, recorder_t, stage_t::critical_points>,
        timed_operation_t<gain_target_builder_t, recorder_t, stage_t::target>,
        timed_operation_t<sensitivity_target_builder_t, recorder_t, stage_t::target>>;
    using gain_fitter_t = pipeline::configuration::construction::gain_fitter_t<policy_t,
        timed_operation_t<spline_factory_t, recorder_t, stage_t::spline>>;
    using compiler_t
        = pipeline::configuration::construction::gain_compiler_t<policy_t, target_builder_t, gain_fitter_t>;

    static auto create_compiler(curve_factory_t create_curve, recorder_t& recorder) -> compiler_t
    {
        return {
            .build_target = {
                .build_curve = {
                    .admit_curves = {},
                    .create_curve = {{.operation = std::move(create_curve), .recorder = &recorder}},
                    .shape_input = {{.operation = {}, .recorder = &recorder}},
                    .shape_curve = {{
                        .operation = {.negative_output_tolerance = policy_t::spline_gain_tolerance},
                        .recorder = &recorder,
                    }},
                },
                .build_critical_points = {.operation = {.rule = {}}, .recorder = &recorder},
                .build_gain_target = {.operation = {}, .recorder = &recorder},
                .build_sensitivity_target = {
                    .operation = {
                        .build_antiderivative = {},
                        .gain_tolerance = policy_t::target_policy_t::sensitivity_gain_tolerance,
                        .first_query = policy_t::target_policy_t::sensitivity_first_query,
                        .depth_limit = policy_t::target_policy_t::sensitivity_depth_limit,
                    },
                    .recorder = &recorder,
                },
            },
            .fit_gain = {.build_spline = {.operation = {.create_generator = {}}, .recorder = &recorder}},
        };
    }
};

// --------------------------------------------------------------------------------------------------------------------
// measurement
// --------------------------------------------------------------------------------------------------------------------

namespace detail {

/// describes how a quality report misses the production tolerance, or returns nothing if it meets it
template <typename quality_report_t>
auto describe_tolerance_miss(quality_report_t const& quality) -> std::optional<std::string>
{
    auto result = std::string{};
    if (auto const& excess = quality.spline.excess)
    {
        auto const& counts = quality.spline.counts;
        result += std::format("{} of {} spline intervals miss, by up to {:.2g} near {:.6g} ({} out of budget, {} at "
                              "minimum width, {} without a midpoint)",
            counts.above_effective_tolerance(), counts.total(), excess->worst.metric_error,
            from_fixed<float_t>(excess->worst.left), counts.segment_budget_exhausted, counts.children_below_min_width,
            counts.no_interior_midpoint);
    }
    if (auto const warning = quality.integration_warning())
    {
        if (!result.empty()) result += "; ";
        result += std::format("integration misses by about {:.2g} at {:.6g}", warning->error, warning->coordinate);
    }
    if (result.empty()) return std::nullopt;
    return result;
}

/// reorganizes repeated constructions into one summary for each measured quantity
inline auto summarize_constructions(std::vector<construction_times_t> const& constructions, case_report_t& report)
    -> void
{
    auto const summarize = [&](auto const& project) {
        auto samples = std::vector<duration_t>{};
        samples.reserve(constructions.size());
        for (auto const& times : constructions) samples.push_back(project(times));
        return summarize_latency(std::move(samples));
    };

    for (auto index = std::size_t{0}; index < construction_stage_count; ++index)
    {
        report.stages[index] = summarize([&](auto const& times) { return times.stages[index].elapsed; });
    }
    report.through_target = summarize([](auto const& times) { return times[construction_stage_t::target].finished; });
    report.total = summarize([](auto const& times) { return times.total; });
}

} // namespace detail

/// builds the target once and repeatedly evaluates it
///
/// \throws std::runtime_error if the target cannot be built or evaluated
template <typename target_builder_t>
auto measure_evaluation(target_builder_t const& build_target, model::curves_t const& curves,
    typename target_builder_t::scalar_t domain_end, measurement_settings_t const& settings)
    -> target_probe_t<typename target_builder_t::scalar_t>::observation_t
{
    using probe_t = target_probe_t<typename target_builder_t::scalar_t>;
    return build_target(
        curves, domain_end, probe_t{.settings = settings}, [](auto const& error) -> probe_t::observation_t {
            throw std::runtime_error{"target cannot be evaluated: " + describe(error)};
        });
}

/// repeatedly compiles the active curve, creating the curve and every later stage anew each time
///
/// The total covers the whole gain compiler call. That includes admitting the config, which belongs to no stage,
/// destroying the curve and the target, and copying the quality report.
///
/// \throws std::runtime_error if repeated constructions disagree, since their latencies are then not comparable
template <typename curve_factory_t>
auto measure_construction(curve_factory_t const& create_curve, model::curves_t const& curves,
    measurement_settings_t const& settings) -> case_report_t
{
    using graph_t = construction_graph_t<curve_factory_t>;
    using quality_report_t = graph_t::compiler_t::quality_report_t;

    auto recorder = typename graph_t::recorder_t{steady_clock_t{}};
    auto gain = pipeline_t::gain_t{};
    auto const compile = graph_t::create_compiler(create_curve, recorder);

    auto const clock = steady_clock_t{};
    auto const begin = clock();
    auto slowest = duration_t{};
    auto constructions = std::vector<construction_times_t>{};
    auto quality = std::optional<quality_report_t>{};
    for (auto iteration = -settings.warmup_count; iteration < settings.sample_count; ++iteration)
    {
        recorder.start();
        auto const result = compile(gain, curves);
        auto const times = recorder.finish();
        do_not_optimize(gain);

        if (!result)
        {
            if (quality) throw std::runtime_error{"construction failed after succeeding with the same input"};
            using enum construction_stage_t;
            return {
                .outcome = construction_outcome_t::failed,
                .diagnostic = describe(result.error().detail),
                .failed_stage = times.last_stage,
                .time_to_failure = times.total,
                .time_to_target = times.last_stage == spline ? std::optional{times[target].finished} : std::nullopt,
            };
        }
        if (quality && *quality != *result) throw std::runtime_error{"repeated constructions differ in quality"};
        quality = *result;
        if (iteration >= 0) constructions.push_back(times);

        slowest = std::max(slowest, times.total);
        if (iteration + 1 < settings.sample_count && clock() - begin >= settings.time_limit)
        {
            using milliseconds_t = std::chrono::duration<float_t, std::milli>;
            return {
                .outcome = construction_outcome_t::timed_out,
                .diagnostic = std::format("{} of {} constructions finished; the slowest took {:.3f} ms",
                    iteration + settings.warmup_count + 1, settings.sample_count + settings.warmup_count,
                    milliseconds_t{slowest}.count()),
            };
        }
    }

    auto const observation = measure_evaluation(
        compile.build_target, curves, typename graph_t::scalar_t{graph_t::policy_t::domain_end}, settings);

    auto const miss = detail::describe_tolerance_miss(*quality);
    auto report = case_report_t{
        .outcome = miss ? construction_outcome_t::tolerance_missed : construction_outcome_t::within_tolerance,
        .diagnostic = miss.value_or(""),
        .evaluation = observation.latency,
        .quadrature_segment_count = observation.quadrature_segment_count,
        .spline_segment_count = quality->spline.counts.total(),
        .max_spline_error = quality->spline.max_error ? quality->spline.max_error->metric_error : float_t{0},
    };
    detail::summarize_constructions(constructions, report);
    return report;
}

/// checks that the graph measured here still builds the same splines as the production compiler
///
/// \throws std::runtime_error if any registered curve's default config compiles differently in either interpretation
auto verify_production_graph() -> void;

} // namespace crv::performance
