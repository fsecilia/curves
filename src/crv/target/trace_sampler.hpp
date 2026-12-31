// SPDX-License-Identifier: MIT

/// \file
/// \brief samples the traces of a mathematical target
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/target/curve_target.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace crv::target {

/// value of every trace at one coordinate
template <std::floating_point t_scalar_t> struct trace_sample_t
{
    using scalar_t = t_scalar_t;

    scalar_t gain; // G(v)
    scalar_t differential_sensitivity; // S(v) = T'(v), which may exceed any limit authored for the gain

    /// E_T(v) = S(v) / G(v); not present where it is undefined, or where it is too large to represent
    ///
    /// The other traces are valid either way.
    std::optional<scalar_t> transfer_elasticity;

    constexpr auto operator==(trace_sample_t const&) const noexcept -> bool = default;
};

/// classifies coordinates at which no trace can be sampled
enum class trace_coordinate_error_reason_t : uint8_t
{
    not_finite,
    outside_domain,
};

/// describes a coordinate that was rejected before the target was evaluated
template <std::floating_point scalar_t> struct trace_coordinate_error_t
{
    trace_coordinate_error_reason_t reason;
    scalar_t coordinate;
    scalar_t domain_end;

    constexpr auto operator==(trace_coordinate_error_t const&) const noexcept -> bool = default;
};

/// reports a rejected coordinate to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t>
using trace_coordinate_exception_t = diagnostic_exception_t<trace_coordinate_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(trace_coordinate_error_reason_t reason) -> std::string_view
{
    using enum trace_coordinate_error_reason_t;
    switch (reason)
    {
        case not_finite: return "not_finite";
        case outside_domain: return "outside_domain";
    }
    std::unreachable();
}

/// supplies what() for trace_coordinate_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(trace_coordinate_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("trace coordinate {} rejected: {} [0, {}]", diagnostic.coordinate, error_name(diagnostic.reason),
        diagnostic.domain_end);
}

/// divides differential sensitivity by gain where the quotient means something
///
/// The elasticity of the transfer is undefined where the gain is zero. An admitted gain is never truly negative, but
/// positioning a curve at zero can leave its floor a rounding error below. Such a gain stands for zero. Dividing by it
/// would give a plausible number made only of rounding.
///
/// A positive gain at the origin needs no special case. Both operands are the same limit there, so the result is
/// exactly one.
template <std::floating_point scalar_t>
constexpr auto transfer_elasticity(target_response_t<scalar_t> const& response) -> std::optional<scalar_t>
{
    if (!(response.gain > scalar_t{0})) return std::nullopt;

    // a tiny gain can overflow the quotient
    auto const result = response.differential_sensitivity / response.gain;
    if (!std::isfinite(result)) return std::nullopt;
    return result;
}

/// samples every trace of a target at a batch of coordinates
///
/// The type of the target is known here, so evaluation is never indirect. Each coordinate is independent of the others.
/// They may come in any order and may repeat.
///
/// A target need not know the domain that it was assessed over. A gain target defers to its curve, which may accept
/// inputs far beyond it. The sampler therefore checks the domain itself, for every type of target.
///
/// A coordinate or evaluation that fails ends the batch by throwing, so an incomplete batch is never returned.
/// Exceptions from the target propagate unchanged.
template <std::floating_point t_scalar_t> struct trace_sampler_t
{
    using scalar_t = t_scalar_t;
    using sample_t = trace_sample_t<scalar_t>;

    /// \returns one sample for each coordinate, in the same order
    /// \throws trace_coordinate_exception_t<scalar_t> if a coordinate is not in [0, domain_end]
    template <typename target_t>
    auto operator()(target_t const& target, scalar_t domain_end, std::span<scalar_t const> coordinates) const
        -> std::vector<sample_t>
    {
        auto result = std::vector<sample_t>{};
        result.reserve(coordinates.size());
        for (auto const coordinate : coordinates)
        {
            require_coordinate(coordinate, domain_end);
            result.push_back(create_sample(target.response(coordinate)));
        }
        return result;
    }

private:
    static auto require_coordinate(scalar_t coordinate, scalar_t domain_end) -> void
    {
        using enum trace_coordinate_error_reason_t;
        if (!std::isfinite(coordinate)) reject(not_finite, coordinate, domain_end);
        if (coordinate < scalar_t{0} || domain_end < coordinate) reject(outside_domain, coordinate, domain_end);
    }

    static auto create_sample(target_response_t<scalar_t> const& response) -> sample_t
    {
        return {
            .gain = response.gain,
            .differential_sensitivity = response.differential_sensitivity,
            .transfer_elasticity = transfer_elasticity(response),
        };
    }

    [[noreturn]] static auto reject(trace_coordinate_error_reason_t reason, scalar_t coordinate, scalar_t domain_end)
        -> void
    {
        throw trace_coordinate_exception_t<scalar_t>{
            trace_coordinate_error_t<scalar_t>{.reason = reason, .coordinate = coordinate, .domain_end = domain_end}};
    }
};

} // namespace crv::target
