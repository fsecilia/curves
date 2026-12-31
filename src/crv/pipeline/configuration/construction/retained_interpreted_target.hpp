// SPDX-License-Identifier: MIT

/// \file
/// \brief implements a retained target for one concrete type of interpreted target
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_capture.hpp>
#include <crv/pipeline/configuration/construction/gain_fitting.hpp>
#include <crv/pipeline/configuration/retained_target.hpp>
#include <expected>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace crv::pipeline::configuration::construction {

/// owns a concrete interpreted target, and operates on it through its concrete type
///
/// Sampling and fitting can both throw diagnostics. This is the boundary that turns the ones they are known to throw
/// into results.
template <typename t_spline_policy_t, typename t_interpreted_target_t, typename t_trace_sampler_t,
    typename t_spline_factory_t>
class retained_interpreted_target_t final : public retained_target_t<t_spline_policy_t>
{
public:
    using spline_policy_t = t_spline_policy_t;
    using interpreted_target_t = t_interpreted_target_t;
    using trace_sampler_t = t_trace_sampler_t;
    using spline_factory_t = t_spline_factory_t;

    using base_t = retained_target_t<spline_policy_t>;
    using typename base_t::evaluation_error_t;
    using typename base_t::gain_error_t;
    using typename base_t::gain_result_t;
    using typename base_t::gain_t;
    using typename base_t::integration_report_t;
    using typename base_t::sampling_error_t;
    using typename base_t::sampling_result_t;
    using typename base_t::scalar_t;
    using typename base_t::x_t;

    retained_interpreted_target_t(
        interpreted_target_t interpreted, trace_sampler_t sample, spline_factory_t build_spline)
        : interpreted_{std::move(interpreted)}, sample_{std::move(sample)}, build_spline_{std::move(build_spline)}
    {}

    [[nodiscard]] auto sample_traces(std::span<scalar_t const> coordinates) const -> sampling_result_t override
    {
        return capture_evaluation_errors([&] {
            return capture_diagnostics<target::trace_coordinate_error_t<scalar_t>>(
                [&] { return sampling_result_t{sample_(interpreted_.target, interpreted_.domain_end, coordinates)}; },
                [](auto const& error) -> sampling_result_t {
                    return std::unexpected{sampling_error_t{.detail = error}};
                });
        });
    }

    [[nodiscard]] auto compile_gain(gain_t& gain) const -> gain_result_t override
    {
        auto const fail
            = [](auto const& error) -> gain_result_t { return std::unexpected{gain_error_t{.detail = error}}; };

        return capture_evaluation_errors([&] {
            return capture_diagnostics<spline::segment_polynomial_error_t<scalar_t, x_t>,
                spline::residual_error_t<scalar_t, x_t>>(
                [&] { return fit_gain<spline_policy_t>(build_spline_, gain, interpreted_).or_else(fail); }, fail);
        });
    }

    [[nodiscard]] auto domain_end() const noexcept -> scalar_t override { return interpreted_.domain_end; }

    [[nodiscard]] auto critical_points() const noexcept -> std::vector<scalar_t> const& override
    {
        return interpreted_.critical_points;
    }

    [[nodiscard]] auto integration() const noexcept -> std::optional<integration_report_t> const& override
    {
        return interpreted_.integration;
    }

private:
    /// handles what evaluating a finished target can throw, for any operation whose error can hold it
    template <typename operation_t>
    static auto capture_evaluation_errors(operation_t const& operation) -> std::invoke_result_t<operation_t const&>
    {
        using result_t = std::invoke_result_t<operation_t const&>;
        using error_t = result_t::error_type;

        return capture_diagnostics<shaping::curve_evaluation_diagnostic_t<scalar_t>, quadrature::rule_error_t<scalar_t>,
            quadrature::antiderivative_error_t<scalar_t>, target::curve_target_error_t<scalar_t>>(
            operation, [](auto const& error) -> result_t {
                return std::unexpected{error_t{.detail = evaluation_error_t{.detail = error}}};
            });
    }

    interpreted_target_t interpreted_;
    [[no_unique_address]] trace_sampler_t sample_;
    [[no_unique_address]] spline_factory_t build_spline_;
};

} // namespace crv::pipeline::configuration::construction
