// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve config to retained mathematical target
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_capture.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/construction/retained_interpreted_target.hpp>
#include <crv/pipeline/configuration/retained_target.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/target/curve_target_error.hpp>
#include <concepts>
#include <expected>
#include <memory>
#include <utility>
#include <variant>

namespace crv::pipeline::configuration::construction {

/// describes why an authored curve has no mathematical target
///
/// These are the errors that the compiler can report before it starts to fit a spline.
template <std::floating_point scalar_t, typename admission_error_t, typename curve_error_t, typename shaping_error_t>
struct target_construction_error_t
{
    using detail_t = std::variant<admission_error_t, curve_error_t, shaping_error_t, shaping::critical_point_error_t,
        shaping::curve_evaluation_diagnostic_t<scalar_t>, quadrature::partition_error_t<scalar_t>,
        quadrature::rule_error_t<scalar_t>, quadrature::adaptive_error_t<scalar_t>,
        quadrature::antiderivative_cache_error_t<scalar_t>, quadrature::antiderivative_error_t<scalar_t>,
        target::curve_target_error_t<scalar_t>>;

    detail_t detail;

    constexpr auto operator==(target_construction_error_t const&) const noexcept -> bool = default;
};

/// builds the target that the active authored curve describes, and keeps it
///
/// The target builder does all of the mathematical construction. This only takes ownership of the finished target,
/// inside the branch that knows its type, and hides the type from there on.
///
/// Every retained target gets its own copies of the sampler and the spline factory, so it does not refer back here.
template <typename t_spline_policy_t, typename t_target_builder_t, typename t_trace_sampler_t,
    typename t_spline_factory_t>
struct retained_target_builder_t
{
    using spline_policy_t = t_spline_policy_t;
    using target_builder_t = t_target_builder_t;
    using trace_sampler_t = t_trace_sampler_t;
    using spline_factory_t = t_spline_factory_t;

    using scalar_t = spline_policy_t::scalar_t;
    using product_t = std::shared_ptr<retained_target_t<spline_policy_t> const>;
    using error_t = target_construction_error_t<scalar_t, typename target_builder_t::admission_error_t,
        typename target_builder_t::curve_error_t, typename target_builder_t::shaping_error_t>;
    using result_t = std::expected<product_t, error_t>;

    // This domain end can bound a partition. The target builder cannot reject it, so domain_end_error_t is not a
    // construction error.
    static_assert(0 < spline_policy_t::domain_end);

    [[no_unique_address]] target_builder_t build_target;
    [[no_unique_address]] trace_sampler_t sample;
    [[no_unique_address]] spline_factory_t build_spline;

    /// builds a target over the domain that a runtime spline covers
    ///
    /// The product is never null. An error means that there is no target. Missing the integration tolerance is not an
    /// error, and is reported by the target.
    [[nodiscard]] auto operator()(model::curves_t const& curves) const -> result_t
    {
        auto const fail = [](auto error) { return result_t{std::unexpected{error_t{.detail = std::move(error)}}}; };

        return capture_diagnostics<shaping::critical_point_error_t, shaping::curve_evaluation_diagnostic_t<scalar_t>,
            quadrature::partition_error_t<scalar_t>, quadrature::rule_error_t<scalar_t>,
            quadrature::adaptive_error_t<scalar_t>, quadrature::antiderivative_cache_error_t<scalar_t>,
            quadrature::antiderivative_error_t<scalar_t>, target::curve_target_error_t<scalar_t>>(
            [&] {
                return build_target(
                    curves, scalar_t{spline_policy_t::domain_end},
                    [&](auto interpreted) { return result_t{retain(std::move(interpreted))}; }, fail);
            },
            fail);
    }

private:
    template <typename interpreted_target_t> auto retain(interpreted_target_t interpreted) const -> product_t
    {
        using retained_t
            = retained_interpreted_target_t<spline_policy_t, interpreted_target_t, trace_sampler_t, spline_factory_t>;
        return std::make_shared<retained_t const>(std::move(interpreted), sample, build_spline);
    }
};

} // namespace crv::pipeline::configuration::construction
