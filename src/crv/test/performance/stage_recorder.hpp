// SPDX-License-Identifier: MIT

/// \file
/// \brief times the stages of curve construction from outside the components that perform them
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/test/performance/latency_summary.hpp>
#include <array>
#include <cassert>
#include <cstddef>
#include <optional>
#include <utility>

namespace crv::performance {

/// stages that the gain compiler runs, in order
enum class construction_stage_t : uint8_t
{
    curve, // authored curve and its shaping
    critical_points,
    target,
    spline,
    count_
};

constexpr auto construction_stage_count = static_cast<std::size_t>(construction_stage_t::count_);

/// latency of one construction
struct construction_times_t
{
    struct stage_times_t
    {
        duration_t elapsed{}; // time inside the stage, over all of its operations
        duration_t finished{}; // time from the start of construction to the end of the stage

        constexpr auto operator==(stage_times_t const&) const noexcept -> bool = default;
    };

    std::array<stage_times_t, construction_stage_count> stages{};
    std::optional<construction_stage_t> last_stage{}; // where construction ended; not present if no stage began
    duration_t total{};

    constexpr auto operator[](construction_stage_t stage) const noexcept -> stage_times_t const&
    {
        return stages[static_cast<std::size_t>(stage)];
    }

    constexpr auto operator==(construction_times_t const&) const noexcept -> bool = default;
};

/// records when each stage of a construction begins and ends
///
/// The clock returns the time since any fixed origin.
template <typename t_clock_t> class stage_recorder_t
{
public:
    using clock_t = t_clock_t;

    explicit stage_recorder_t(clock_t clock) : clock_{std::move(clock)} {}

    /// discards the previous construction and begins another
    auto start() -> void
    {
        times_ = {};
        start_ = clock_();
    }

    /// runs an operation as part of a stage
    ///
    /// An operation that throws is recorded too, so last_stage names the stage that failed.
    template <typename operation_t> auto measure(construction_stage_t stage, operation_t&& operation) -> decltype(auto)
    {
        times_.last_stage = stage;
        auto const scope = stage_scope_t{*this, stage};
        return std::forward<operation_t>(operation)();
    }

    /// ends the construction
    auto finish() -> construction_times_t
    {
        times_.total = clock_() - start_;
        return times_;
    }

private:
    // records on destruction, so the operation's result is returned without another move
    class stage_scope_t
    {
    public:
        stage_scope_t(stage_recorder_t& recorder, construction_stage_t stage)
            : recorder_{recorder}, stage_{stage}, begin_{recorder.clock_()}
        {}

        stage_scope_t(stage_scope_t const&) = delete;
        auto operator=(stage_scope_t const&) -> stage_scope_t& = delete;

        ~stage_scope_t()
        {
            auto const end = recorder_.clock_();
            auto& times = recorder_.times_.stages[static_cast<std::size_t>(stage_)];
            times.elapsed += end - begin_;
            times.finished = end - recorder_.start_;
        }

    private:
        stage_recorder_t& recorder_;
        construction_stage_t stage_;
        duration_t begin_;
    };

    [[no_unique_address]] clock_t clock_;
    duration_t start_{};
    construction_times_t times_{};
};

/// forwards a call to an injected operation and records it as part of a stage
template <typename t_operation_t, typename t_recorder_t, construction_stage_t stage> struct timed_operation_t
{
    using operation_t = t_operation_t;
    using recorder_t = t_recorder_t;

    operation_t operation;
    recorder_t* recorder;

    template <typename... args_t> auto operator()(args_t&&... args) const -> decltype(auto)
    {
        return recorder->measure(stage, [&]() -> decltype(auto) { return operation(std::forward<args_t>(args)...); });
    }
};

/// times an operation whose consumer also names its error type
template <typename t_operation_t, typename t_recorder_t, construction_stage_t stage>
struct timed_fallible_operation_t : timed_operation_t<t_operation_t, t_recorder_t, stage>
{
    using error_t = t_operation_t::error_t;
};

} // namespace crv::performance
