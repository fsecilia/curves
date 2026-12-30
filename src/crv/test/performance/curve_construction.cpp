// SPDX-License-Identifier: MIT

/// \file
/// \brief measures how long it takes to construct a curve, its interpreted target, and its runtime spline
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation_reflection.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/test/performance/curve_construction_corpus.hpp>
#include <crv/test/performance/curve_construction_measurement.hpp>
#include <crv/test/performance/isolated_run.hpp>
#include <charconv>
#include <cstdlib>
#include <expected>
#include <functional>
#include <iostream>
#include <iterator>
#include <ranges>
#include <span>
#include <vector>

namespace crv::performance {
namespace {

using milliseconds_t = std::chrono::duration<float_t, std::milli>;
using microseconds_t = std::chrono::duration<float_t, std::micro>;

struct options_t
{
    measurement_settings_t settings{};
    int_t budget_ms = 50;
    int_t timeout_ms = 10'000; // zero runs every case in this process, without a limit
    std::string_view filter{};
    std::optional<interpretation_t> interpretation{};
    bool list = false;
};

constexpr auto usage = std::string_view{
    R"(usage: performance_test_curve_construction [options]

  --list                   print the corpus and its parameters, then exit
  --case TEXT              run only cases whose name contains TEXT
  --interpretation NAME    run only gain or sensitivity
  --samples N              measured constructions per case (21)
  --warmup N               unmeasured constructions before them (3)
  --budget-ms N            interactive latency budget (50)
  --timeout-ms N           limit for all constructions and evaluations of one case (10000)
                           0 runs cases in this process without a limit, for profilers and debuggers
)"};

// --------------------------------------------------------------------------------------------------------------------
// options
// --------------------------------------------------------------------------------------------------------------------

/// thrown for a command line that cannot be run
struct usage_error_t : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

auto parse_count(std::string_view option, std::string_view text, int_t min) -> int_t
{
    auto value = int_t{};
    auto const end = text.data() + text.size();
    auto const result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value < min)
    {
        throw usage_error_t{std::format("{} needs an integer of at least {}, not \"{}\"", option, min, text)};
    }
    return value;
}

auto parse_options(std::span<char const* const> arguments) -> options_t
{
    auto options = options_t{};
    for (auto index = std::size_t{0}; index < arguments.size(); ++index)
    {
        auto const option = std::string_view{arguments[index]};
        if (option == "--list")
        {
            options.list = true;
            continue;
        }

        if (index + 1 == arguments.size()) throw usage_error_t{std::format("{} is unknown or needs a value", option)};
        auto const value = std::string_view{arguments[++index]};
        if (option == "--case") options.filter = value;
        else if (option == "--samples") options.settings.sample_count = parse_count(option, value, 1);
        else if (option == "--warmup") options.settings.warmup_count = parse_count(option, value, 0);
        else if (option == "--budget-ms") options.budget_ms = parse_count(option, value, 1);
        else if (option == "--timeout-ms") options.timeout_ms = parse_count(option, value, 0);
        else if (option == "--interpretation")
        {
            options.interpretation = reflection::from_string<interpretation_t>(value);
            if (!options.interpretation) throw usage_error_t{std::format("unknown interpretation \"{}\"", value)};
        }
        else throw usage_error_t{std::format("unknown option {}", option)};
    }
    return options;
}

// --------------------------------------------------------------------------------------------------------------------
// results
// --------------------------------------------------------------------------------------------------------------------

struct result_t
{
    std::string name; // case and interpretation
    std::expected<case_report_t, isolated_run_error_t> report;

    auto completed() const -> bool { return report && report->outcome != construction_outcome_t::failed; }
};

auto stage_name(construction_stage_t stage) -> std::string_view
{
    switch (stage)
    {
        case construction_stage_t::curve: return "curve";
        case construction_stage_t::critical_points: return "critical points";
        case construction_stage_t::target: return "target";
        case construction_stage_t::spline: return "spline";
        case construction_stage_t::count_: break;
    }
    std::unreachable();
}

/// finds the stage with the largest median latency
auto dominant_stage(case_report_t const& report) -> construction_stage_t
{
    auto const longest = std::ranges::max_element(report.stages, {}, &latency_summary_t::median);
    return static_cast<construction_stage_t>(std::ranges::distance(report.stages.begin(), longest));
}

auto describe(isolated_run_error_t const& error, options_t const& options) -> std::string
{
    switch (error.reason)
    {
        case isolated_run_error_reason_t::timed_out: return std::format("exceeded {} ms", options.timeout_ms);
        case isolated_run_error_reason_t::signaled: return std::format("ended by signal {}", error.detail);
        case isolated_run_error_reason_t::exited: return std::format("exited with status {}", error.detail);
    }
    std::unreachable();
}

auto run_case(construction_case_t const& construction_case, interpretation_t interpretation, options_t const& options)
    -> result_t
{
    auto const measure = [&] { return construction_case.measure(interpretation, options.settings); };
    auto name = std::format("{} {}", construction_case.name, reflection::to_string(interpretation).value());
    if (options.timeout_ms == 0) return {.name = std::move(name), .report = measure()};
    return {.name = std::move(name), .report = run_isolated(std::chrono::milliseconds{options.timeout_ms}, measure)};
}

// --------------------------------------------------------------------------------------------------------------------
// report
// --------------------------------------------------------------------------------------------------------------------

auto print_corpus(std::span<construction_case_t const> cases) -> void
{
    std::cout << "| Case | Wiring | Parameters |\n|---|---|---|\n";
    for (auto const& entry : cases)
    {
        auto const wiring = entry.wiring == case_wiring_t::production ? "production" : "injected";
        std::cout << std::format("| {} | {} | {} |\n", entry.name, wiring, entry.parameters);
    }
}

auto print_environment(options_t const& options) -> void
{
    std::cout << "compiler:    " << __VERSION__ << '\n';
#if defined(__OPTIMIZE__)
    std::cout << "optimized:   yes\n";
#else
    std::cout << "optimized:   NO - THESE LATENCIES DO NOT DESCRIBE A RELEASE BUILD\n";
#endif
#if defined(NDEBUG)
    std::cout << "assertions:  off\n";
#else
    std::cout << "assertions:  ON - LATENCIES INCLUDE THEM\n";
#endif
    std::cout << std::format(
        "samples:     {} after {} warmups\n", options.settings.sample_count, options.settings.warmup_count);
    std::cout << std::format("budget:      {} ms\n", options.budget_ms);
    if (options.timeout_ms > 0) std::cout << std::format("timeout:     {} ms per case\n", options.timeout_ms);
    else std::cout << "timeout:     none; cases share one process\n";
    std::cout << std::format("evaluations: {} per batch\n\n",
        construction_graph_t<model::authored_curve_factory_t<float_t>>::probe_t::evaluation_count);
}

template <typename unit_t> auto format_latency(latency_summary_t const& latency, int_t precision) -> std::string
{
    return std::format(
        "{:.{}f} / {:.{}f}", unit_t{latency.median}.count(), precision, unit_t{latency.max}.count(), precision);
}

auto print_table_header() -> void
{
    std::cout << "Latencies are median / max.\n\n"
                 "| Case | Curve, us | Points, us | Target, ms | Spline, ms | Through target, ms | Total, ms | "
                 "Evaluations, ms | Quadrature segments | Spline segments | Spline error | Tolerance |\n"
                 "|---|---|---|---|---|---|---|---|---|---|---|---|\n";
}

auto print_row(result_t const& result) -> void
{
    if (!result.completed())
    {
        std::cout << std::format("| {} | no result |||||||||||\n", result.name) << std::flush;
        return;
    }

    using enum construction_stage_t;
    auto const& report = *result.report;
    std::cout << std::format("| {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {:.2g} | {} |\n", result.name,
        format_latency<microseconds_t>(report[curve], 2), format_latency<microseconds_t>(report[critical_points], 2),
        format_latency<milliseconds_t>(report[target], 3), format_latency<milliseconds_t>(report[spline], 3),
        format_latency<milliseconds_t>(report.through_target, 3), format_latency<milliseconds_t>(report.total, 3),
        format_latency<milliseconds_t>(report.evaluation, 3), report.quadrature_segment_count,
        report.spline_segment_count, report.max_spline_error,
        report.outcome == construction_outcome_t::within_tolerance ? "met" : "MISSED")
              << std::flush;
}

/// prints a list, or says that it is empty so that an absent problem is not mistaken for an unchecked one
auto print_section(std::string_view title, std::vector<std::string> const& lines) -> void
{
    std::cout << std::format("\n{}: {}\n", title, lines.size());
    for (auto const& line : lines) std::cout << "- " << line << '\n';
}

/// describes the results that a finding applies to
template <typename describe_t>
auto collect(std::span<result_t const> results, describe_t const& describe_result) -> std::vector<std::string>
{
    auto lines = std::vector<std::string>{};
    for (auto const& result : results)
    {
        if (auto const line = describe_result(result)) lines.push_back(std::format("{}: {}", result.name, *line));
    }
    return lines;
}

using line_t = std::optional<std::string>;

/// ranks completed cases by one of their latencies
auto rank_slowest(std::span<result_t const> results, latency_summary_t case_report_t::* latency)
    -> std::vector<std::string>
{
    static constexpr auto rank_count = std::ptrdiff_t{8};

    auto ranked = std::vector<std::pair<latency_summary_t, result_t const*>>{};
    for (auto const& result : results)
    {
        if (result.completed()) ranked.emplace_back((*result.report).*latency, &result);
    }
    std::ranges::sort(ranked, std::ranges::greater{}, [](auto const& entry) { return entry.first.median; });

    auto lines = std::vector<std::string>{};
    for (auto const& [summary, result] : ranked | std::views::take(rank_count))
    {
        auto const stage = dominant_stage(*result->report);
        auto const share = 100.0 * milliseconds_t{(*result->report)[stage].median}.count()
            / milliseconds_t{result->report->total.median}.count();
        lines.push_back(std::format("{}: {} ms; largest stage is {}, {:.0f}% of the total", result->name,
            format_latency<milliseconds_t>(summary, 3), stage_name(stage), share));
    }
    return lines;
}

auto print_findings(std::span<result_t const> results, options_t const& options) -> void
{
    auto const budget = std::chrono::milliseconds{options.budget_ms};

    print_section("over budget, by maximum latency", collect(results, [&](result_t const& result) -> line_t {
        if (!result.completed() || result.report->total.max <= budget) return std::nullopt;
        auto const& report = *result.report;
        return std::format("{} ms through target{}, {} ms in total; largest stage is {}",
            format_latency<milliseconds_t>(report.through_target, 3),
            report.through_target.max > budget ? " (over)" : "", format_latency<milliseconds_t>(report.total, 3),
            stage_name(dominant_stage(report)));
    }));
    print_section("tolerance misses", collect(results, [](result_t const& result) -> line_t {
        if (!result.report || result.report->outcome != construction_outcome_t::tolerance_missed) return std::nullopt;
        return std::string{result.report->diagnostic.view()};
    }));
    print_section("construction failures", collect(results, [](result_t const& result) -> line_t {
        if (!result.report || result.report->outcome != construction_outcome_t::failed) return std::nullopt;
        auto const& report = *result.report;
        auto line = std::format("{} stage, after {:.3f} ms: {}",
            report.failed_stage ? stage_name(*report.failed_stage) : "no",
            milliseconds_t{report.time_to_failure}.count(), report.diagnostic.view());
        if (report.time_to_target)
        {
            line += std::format(
                "; its target was complete after {:.3f} ms", milliseconds_t{*report.time_to_target}.count());
        }
        return line;
    }));

    auto const has_reason = [](result_t const& result, isolated_run_error_reason_t reason) {
        return !result.report && result.report.error().reason == reason;
    };
    print_section("timeouts", collect(results, [&](result_t const& result) -> line_t {
        if (!has_reason(result, isolated_run_error_reason_t::timed_out)) return std::nullopt;
        return describe(result.report.error(), options);
    }));
    print_section("benchmark errors", collect(results, [&](result_t const& result) -> line_t {
        if (result.report || has_reason(result, isolated_run_error_reason_t::timed_out)) return std::nullopt;
        return describe(result.report.error(), options);
    }));

    print_section("slowest through target", rank_slowest(results, &case_report_t::through_target));
    print_section("slowest in total", rank_slowest(results, &case_report_t::total));
}

// --------------------------------------------------------------------------------------------------------------------
// main
// --------------------------------------------------------------------------------------------------------------------

/// runs the selected cases
///
/// Slow, imprecise, and failed constructions are findings, not errors. Only a benchmark that could not do its job
/// returns failure.
auto run(options_t const& options) -> int
{
    auto cases = create_construction_corpus();
    std::erase_if(cases, [&](auto const& entry) { return !entry.name.contains(options.filter); });
    if (cases.empty()) throw usage_error_t{std::format("no case name contains \"{}\"", options.filter)};

    if (options.list)
    {
        print_corpus(cases);
        return EXIT_SUCCESS;
    }

    verify_production_graph();
    print_environment(options);
    print_table_header();

    auto results = std::vector<result_t>{};
    for (auto const& entry : cases)
    {
        for (auto const interpretation : {interpretation_t::gain, interpretation_t::sensitivity})
        {
            if (options.interpretation && *options.interpretation != interpretation) continue;
            results.push_back(run_case(entry, interpretation, options));
            print_row(results.back());
        }
    }
    print_findings(results, options);

    auto const is_benchmark_error = [](result_t const& result) {
        return !result.report && result.report.error().reason != isolated_run_error_reason_t::timed_out;
    };
    return std::ranges::any_of(results, is_benchmark_error) ? EXIT_FAILURE : EXIT_SUCCESS;
}

auto main(std::span<char const* const> arguments) -> int
{
    try
    {
        return run(parse_options(arguments));
    }
    catch (usage_error_t const& error)
    {
        std::cerr << error.what() << "\n\n" << usage;
        return 2;
    }
    catch (std::exception const& exception)
    {
        std::cerr << "benchmark failed: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}

} // namespace
} // namespace crv::performance

auto main(int argc, char** argv) -> int
{
    return crv::performance::main({argv + 1, static_cast<std::size_t>(argc - 1)});
}
