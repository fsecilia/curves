// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve to production gain spline
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/construction/gain_quality_report.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/spline/construction/curve_target_error.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <concepts>
#include <expected>
#include <limits>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration::construction {

template <std::floating_point scalar_t, is_fixed x_t, typename shaping_error_t, typename curve_error_t,
    typename admission_error_t>
struct gain_compilation_error_t
{
    using detail_t
        = std::variant<shaping_error_t, spline::spline_construction_error_t<x_t>, shaping::critical_point_error_t,
            shaping::curve_evaluation_diagnostic_t<scalar_t>, quadrature::partition_error_t<scalar_t>,
            quadrature::rule_error_t<scalar_t>, quadrature::adaptive_error_t<scalar_t>,
            quadrature::antiderivative_cache_error_t<scalar_t>, quadrature::antiderivative_error_t<scalar_t>,
            spline::curve_target_error_t<scalar_t>, spline::segment_polynomial_error_t<scalar_t, x_t>,
            spline::residual_error_t<scalar_t, x_t>, curve_error_t, admission_error_t>;

    detail_t detail;

    constexpr auto operator==(gain_compilation_error_t const&) const noexcept -> bool = default;
};

// compiles the curve that an injected builder passes to it
//
// The curve builder owns everything up to the finished mathematical curve. The compiler continues from there with the
// concrete type of the curve, so evaluation during construction is never indirect.
template <typename t_spline_policy_t, typename t_curve_builder_t, typename t_critical_point_builder_t,
    typename t_gain_target_builder_t, typename t_sensitivity_target_builder_t, typename t_spline_factory_t>
struct gain_compiler_t
{
    using spline_policy_t = t_spline_policy_t;
    using curve_builder_t = t_curve_builder_t;
    using critical_point_builder_t = t_critical_point_builder_t;
    using gain_target_builder_t = t_gain_target_builder_t;
    using sensitivity_target_builder_t = t_sensitivity_target_builder_t;
    using spline_factory_t = t_spline_factory_t;

    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using error_t = gain_compilation_error_t<scalar_t, x_t, typename curve_builder_t::shaping_error_t,
        typename curve_builder_t::curve_error_t, typename curve_builder_t::admission_error_t>;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using result_t = std::expected<quality_report_t, error_t>;

    static_assert(std::same_as<typename spline_policy_t::spline_t, pipeline_t::gain_t>);

    // The critical point builder cannot reject this domain end, so domain_end_error_t is not a compilation error.
    static_assert(0 < spline_policy_t::domain_end
        && spline_policy_t::domain_end <= (std::numeric_limits<typename x_t::value_t>::max() >> x_t::frac_bits));

    // The spline tolerance is a policy constant, so spline_tolerance_error_t is not a compilation error. Admission
    // throws for an invalid constant, which fails constant evaluation here.
    static_assert(spline::admit_spline_tolerance(scalar_t{spline_policy_t::spline_gain_tolerance}) >= scalar_t{0});

    [[no_unique_address]] curve_builder_t build_curve;
    [[no_unique_address]] critical_point_builder_t build_critical_points;
    [[no_unique_address]] gain_target_builder_t build_gain_target;
    [[no_unique_address]] sensitivity_target_builder_t build_sensitivity_target;
    [[no_unique_address]] spline_factory_t build_spline;

    // compiles the authored curve into the runtime gain spline
    //
    // Success returns how well the spline fits the curve. Compilation is best effort, so missing a tolerance is
    // reported there and is not an error. An error means that the curve is invalid or cannot be represented at all.
    auto operator()(pipeline_t::gain_t& gain, model::curves_t const& curves) const -> result_t
    {
        try
        {
            return build_curve(
                curves, domain_end,
                [&](auto curve, curves::curve_interpretation_t interpretation) {
                    return compile_curve(gain, std::move(curve), interpretation);
                },
                [](auto error) { return result_t{std::unexpected{error_t{.detail = std::move(error)}}}; });
        }
        catch (shaping::critical_point_exception_t const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (shaping::curve_evaluation_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (quadrature::partition_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (quadrature::rule_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (quadrature::adaptive_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (quadrature::antiderivative_cache_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (quadrature::antiderivative_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (spline::curve_target_exception_t<scalar_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (spline::segment_polynomial_exception_t<scalar_t, x_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
        catch (spline::residual_exception_t<scalar_t, x_t> const& exception)
        {
            return std::unexpected{error_t{.detail = exception.diagnostic()}};
        }
    }

private:
    // the curve is built, partitioned, and integrated over the same domain
    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    template <typename curve_t>
    auto compile_curve(pipeline_t::gain_t& gain, curve_t curve, curves::curve_interpretation_t interpretation) const
        -> result_t
    {
        auto critical_points = build_critical_points(curve, domain_end);

        switch (interpretation)
        {
            case curves::curve_interpretation_t::gain:
                return compile_gain_curve(gain, std::move(curve), std::move(critical_points.spline));
            case curves::curve_interpretation_t::sensitivity:
                return compile_sensitivity_curve(gain, std::move(curve), std::move(critical_points));
        }

        std::unreachable();
    }

    template <typename curve_t>
    auto compile_gain_curve(pipeline_t::gain_t& gain, curve_t curve, std::vector<x_t> spline_points) const -> result_t
    {
        return compile_target(gain, build_gain_target(std::move(curve)), std::move(spline_points));
    }

    template <typename curve_t, typename critical_points_t>
    auto compile_sensitivity_curve(pipeline_t::gain_t& gain, curve_t curve, critical_points_t critical_points) const
        -> result_t
    {
        auto target = build_sensitivity_target(std::move(curve), domain_end, critical_points.integration);
        return compile_target(
            gain, std::move(target.target), std::move(critical_points.spline), target.limited_gain_error);
    }

    template <typename target_t>
    auto compile_target(pipeline_t::gain_t& gain, target_t target, std::vector<x_t> spline_points,
        std::optional<typename quality_report_t::integration_error_t> integration_error = std::nullopt) const
        -> result_t
    {
        auto spline_result
            = build_spline(gain, std::move(target), spline_policy_t::spline_gain_tolerance, std::move(spline_points));
        if (!spline_result) return std::unexpected{error_t{.detail = spline_result.error()}};
        return quality_report_t{.spline = *std::move(spline_result), .integration_error = integration_error};
    }
};

} // namespace crv::pipeline::configuration::construction
