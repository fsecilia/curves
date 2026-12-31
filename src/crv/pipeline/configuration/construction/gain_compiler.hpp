// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve to production gain spline
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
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
#include <crv/spline/construction/spline_partition.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <concepts>
#include <expected>
#include <limits>
#include <utility>
#include <variant>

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

// compiles the target that an injected builder passes to it
//
// The target builder owns everything up to the finished mathematical target. The compiler rounds its critical points to
// knots and fits a spline to it. It continues with the concrete type of the target, so evaluation during fitting is
// never indirect.
template <typename t_spline_policy_t, typename t_target_builder_t, typename t_spline_factory_t> struct gain_compiler_t
{
    using spline_policy_t = t_spline_policy_t;
    using target_builder_t = t_target_builder_t;
    using spline_factory_t = t_spline_factory_t;

    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using error_t = gain_compilation_error_t<scalar_t, x_t, typename target_builder_t::shaping_error_t,
        typename target_builder_t::curve_error_t, typename target_builder_t::admission_error_t>;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using result_t = std::expected<quality_report_t, error_t>;

    static_assert(std::same_as<typename spline_policy_t::spline_t, pipeline_t::gain_t>);

    // This domain end can bound a partition and has an exact fixed value. Neither the target builder nor the spline
    // partition can reject it, so their domain end errors are not compilation errors.
    static_assert(0 < spline_policy_t::domain_end
        && spline_policy_t::domain_end <= (std::numeric_limits<typename x_t::value_t>::max() >> x_t::frac_bits));

    // The spline tolerance is a policy constant, so spline_tolerance_error_t is not a compilation error. Admission
    // throws for an invalid constant, which fails constant evaluation here.
    static_assert(spline::admit_spline_tolerance(scalar_t{spline_policy_t::spline_gain_tolerance}) >= scalar_t{0});

    [[no_unique_address]] target_builder_t build_target;
    [[no_unique_address]] spline_factory_t build_spline;

    // compiles the authored curve into the runtime gain spline
    //
    // Success returns how well the spline fits the curve. Compilation is best effort, so missing a tolerance is
    // reported there and is not an error. An error means that the curve is invalid or cannot be represented at all.
    //
    // The same diagnostics can come from building the target or from evaluating it while fitting. Either way there is
    // no spline, so they are translated alike.
    auto operator()(pipeline_t::gain_t& gain, model::curves_t const& curves) const -> result_t
    {
        try
        {
            return build_target(
                curves, domain_end, [&](auto target) { return compile_target(gain, std::move(target)); },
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
    // the target is built over the same domain that the spline covers
    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    template <typename interpreted_target_t>
    auto compile_target(pipeline_t::gain_t& gain, interpreted_target_t interpreted) const -> result_t
    {
        auto spline_result = build_spline(gain, std::move(interpreted.target), spline_policy_t::spline_gain_tolerance,
            spline::create_spline_partition<x_t>(interpreted.critical_points, domain_end));
        if (!spline_result) return std::unexpected{error_t{.detail = spline_result.error()}};

        return quality_report_t{
            .spline = *std::move(spline_result),
            .integration_error
            = interpreted.integration.and_then([](auto const& report) { return report.limited_gain_error; }),
        };
    }
};

} // namespace crv::pipeline::configuration::construction
