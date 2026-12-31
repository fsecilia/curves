// SPDX-License-Identifier: MIT

/// \file
/// \brief finished mathematical target that can be kept without knowing its type
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_quality_report.hpp>
#include <crv/pipeline/configuration/construction/thrown_diagnostics.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/target/trace_sampler.hpp>
#include <concepts>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration {

/// describes a finished target that could not be evaluated at some input
///
/// The detail comes from whichever part failed: the authored curve, the quadrature rule, the antiderivative, or the
/// target itself. Its coordinate is the input of that part. A curve that fails inside an integral reports a quadrature
/// node, which is not the coordinate that was sampled.
template <std::floating_point scalar_t> struct target_evaluation_error_t
{
    using detail_t = construction::target_evaluation_diagnostics_t<scalar_t>::template variant_t<>;

    detail_t detail;

    constexpr auto operator==(target_evaluation_error_t const&) const noexcept -> bool = default;
};

/// describes why a batch of traces has no samples
///
/// Either a coordinate was invalid, or the target could not be evaluated at a valid one. A coordinate before the first
/// query of a sensitivity is inside the domain, so its target rejects it, and it is an evaluation error.
template <std::floating_point scalar_t> struct trace_sampling_error_t
{
    using detail_t = std::variant<target::trace_coordinate_error_t<scalar_t>, target_evaluation_error_t<scalar_t>>;

    detail_t detail;

    constexpr auto operator==(trace_sampling_error_t const&) const noexcept -> bool = default;
};

/// describes why a retained target has no runtime gain spline
///
/// Either the target could not be evaluated, or it could and the runtime format cannot represent it. Neither one
/// affects the target, which can still be sampled.
template <std::floating_point scalar_t, is_fixed x_t> struct retained_gain_error_t
{
    using detail_t = construction::gain_fitting_diagnostics_t<scalar_t,
        x_t>::template variant_t<target_evaluation_error_t<scalar_t>, spline::spline_construction_error_t<x_t>>;

    detail_t detail;

    constexpr auto operator==(retained_gain_error_t const&) const noexcept -> bool = default;
};

/// finished mathematical target, kept for repeated use
///
/// The type of a target depends on the authored curve and its interpretation. This hides that type from consumers that
/// keep one. The object owns the target and everything it needs, including its quadrature cache, so it outlives the
/// config and the builder.
///
/// Each operation is dispatched once. The work inside it uses the concrete type of the target, so individual
/// evaluations are never indirect.
///
/// The object never changes. Hold it as a pointer to const, and copy the pointer to share it. No operation rebuilds or
/// invalidates the target, whether it succeeds or fails.
///
/// Failures that an operation expects are in its result. Any other exception propagates unchanged.
template <typename t_spline_policy_t> class retained_target_t
{
public:
    using spline_policy_t = t_spline_policy_t;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = spline_policy_t::spline_t;
    using integration_report_t = model::construction::integration_report_t<scalar_t>;
    using integration_error_t = quadrature::mean_error_t<scalar_t>;

    using sample_t = target::trace_sample_t<scalar_t>;
    using evaluation_error_t = target_evaluation_error_t<scalar_t>;
    using sampling_error_t = trace_sampling_error_t<scalar_t>;
    using sampling_result_t = std::expected<std::vector<sample_t>, sampling_error_t>;

    using quality_report_t = construction::gain_quality_report_t<typename spline_policy_t::refinement_report_t>;
    using gain_error_t = retained_gain_error_t<scalar_t, x_t>;
    using gain_result_t = std::expected<quality_report_t, gain_error_t>;

    /// largest gain error to publish without a warning, whether or not a spline is fitted
    static constexpr auto gain_tolerance = scalar_t{spline_policy_t::spline_gain_tolerance};

    retained_target_t(retained_target_t const&) = delete;
    auto operator=(retained_target_t const&) -> retained_target_t& = delete;
    virtual ~retained_target_t() = default;

    /// samples the traces of the final shaped and interpreted target
    ///
    /// Coordinates may be zero or anywhere in [first_query(), domain_end()], in any order, and may repeat. Each sample
    /// depends only on its own coordinate.
    ///
    /// Success has one sample for each coordinate, in the same order. One coordinate that fails fails the whole batch,
    /// so there is never a partial result. An elasticity that is undefined is not a failure.
    [[nodiscard]] virtual auto sample_traces(std::span<scalar_t const> coordinates) const -> sampling_result_t = 0;

    /// fits the runtime gain spline to the target, exactly as the compiler does
    ///
    /// Success returns how well the spline fits, which may be worse than the tolerance. The gain is unchanged on
    /// failure.
    [[nodiscard]] virtual auto compile_gain(gain_t& gain) const -> gain_result_t = 0;

    /// right edge of the domain that the target was built and assessed over
    [[nodiscard]] virtual auto domain_end() const noexcept -> scalar_t = 0;

    /// smallest positive coordinate that the target was assessed at; zero if there is no such limit
    ///
    /// The origin can always be sampled. Between it and a positive first query, the target rejects every coordinate.
    [[nodiscard]] virtual auto first_query() const noexcept -> scalar_t = 0;

    /// every distinct critical point strictly inside the domain, in order
    [[nodiscard]] virtual auto critical_points() const noexcept -> std::vector<scalar_t> const& = 0;

    /// how accurately a sensitivity was integrated; not present for a gain, which is not integrated
    ///
    /// Missing the requested tolerance limits the quality of the target. It is not a failure.
    [[nodiscard]] virtual auto integration() const noexcept -> std::optional<integration_report_t> const& = 0;

    /// integration error that is worth a warning, by the same rule as a compiled gain
    [[nodiscard]] auto excessive_integration_error() const noexcept -> std::optional<integration_error_t>
    {
        auto const limited_error = integration().and_then([](auto const& report) { return report.limited_gain_error; });
        return construction::find_excessive_integration_error(limited_error, gain_tolerance);
    }

protected:
    retained_target_t() = default;
};

} // namespace crv::pipeline::configuration
