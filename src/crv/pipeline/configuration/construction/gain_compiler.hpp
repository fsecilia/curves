// SPDX-License-Identifier: MIT

/// \file
/// \brief authored curve to production gain spline
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/config.hpp>
#include <crv/model/curves/traits.hpp>
#include <crv/model/shaping/critical_point_error.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/pipeline.hpp>
#include <crv/quadrature/adaptive_error.hpp>
#include <crv/quadrature/antiderivative_cache_error.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <crv/quadrature/integral.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <crv/spline/construction/curve_target_error.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <crv/tuple.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <expected>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration::construction {

enum class domain_end_error_reason_t : uint8_t
{
    not_finite,
    not_positive,
    not_representable, // rounded value is outside the fixed range
    rounds_to_zero,
};

// describes a domain end that cannot bound both the scalar and the fixed partition
template <std::floating_point scalar_t> struct domain_end_error_t
{
    domain_end_error_reason_t reason;
    scalar_t domain_end;

    constexpr auto operator==(domain_end_error_t const&) const noexcept -> bool = default;
};

// reports a rejected domain end to the builder's hosted callers
template <std::floating_point scalar_t>
using domain_end_exception_t = diagnostic_exception_t<domain_end_error_t<scalar_t>>;

// names the reason in untranslated diagnostics
constexpr auto error_name(domain_end_error_reason_t reason) -> std::string_view
{
    using enum domain_end_error_reason_t;
    switch (reason)
    {
        case not_finite: return "not_finite";
        case not_positive: return "not_positive";
        case not_representable: return "not_representable";
        case rounds_to_zero: return "rounds_to_zero";
    }
    std::unreachable();
}

// supplies what() for domain_end_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(domain_end_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("domain end {} rejected: {}", diagnostic.domain_end, error_name(diagnostic.reason));
}

// builds scalar integration and fixed spline partitions from finite critical points
//
// The domain end must be finite and positive and must round to a positive representable fixed value. It need not lie on
// the fixed grid: the scalar partition uses it as given and the fixed partition uses its nearest fixed value. It is
// checked before the curve is asked for points.
//
// Shaping can move distinct points so close together that the quadrature rule cannot place separate samples between
// them. Two points that coincide on paper can also land one rounding step apart. Adaptive quadrature rejects such an
// interval, so the integration partition leaves out any point that the rule cannot resolve from the previous admitted
// point, or from the domain end. Every interval of the result is therefore resolved, including the first and last.
//
// Leaving a point out says nothing about the feature there. The curve is unchanged, so quadrature still samples that
// feature and must converge on it or report that it could not. The spline partition is not restricted. It keeps every
// point that has its own fixed coordinate, because spline construction accepts intervals one quantum wide.
//
// The rule must be the one that integrates the partition.
template <std::floating_point t_scalar_t, is_fixed t_x_t, typename t_rule_t>
    requires quadrature::classifies_geometry<t_rule_t, t_scalar_t>
struct critical_point_builder_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;
    using rule_t = t_rule_t;

    struct result_t
    {
        std::vector<scalar_t> integration;
        std::vector<x_t> spline;
    };

    [[no_unique_address]] rule_t rule;

    template <typename curve_t> auto operator()(curve_t const& curve, scalar_t domain_end) const -> result_t
    {
        auto const fixed_domain_end = admit_domain_end(domain_end);

        auto points = curve.critical_points();
        shaping::require_finite_critical_points(points, shaping::critical_point_origin_t::curve);
        std::erase_if(points, [&](auto value) { return !(scalar_t{0} < value && value < domain_end); });
        std::ranges::sort(points);

        return {
            .integration = build_integration_partition(points, domain_end),
            .spline = build_spline_partition(points, fixed_domain_end),
        };
    }

private:
    // admits sorted interior points that the rule resolves from their admitted neighbors
    auto build_integration_partition(std::vector<scalar_t> const& points, scalar_t domain_end) const
        -> std::vector<scalar_t>
    {
        auto result = std::vector<scalar_t>{};
        result.reserve(points.size());
        auto previous = scalar_t{0};
        for (auto const point : points)
        {
            // compare with the last admitted point, so a chain of close points cannot remove more than it has to
            if (!rule.resolves(previous, point) || !rule.resolves(point, domain_end)) continue;
            result.push_back(point);
            previous = point;
        }
        return result;
    }

    // rounds sorted interior points to distinct fixed coordinates inside the fixed domain
    static auto build_spline_partition(std::vector<scalar_t> const& points, x_t fixed_domain_end) -> std::vector<x_t>
    {
        auto result = std::vector<x_t>{};
        result.reserve(points.size());
        for (auto const point : points)
        {
            // rounding is monotonic, so a point inside the admitted domain is representable too
            auto const fixed_point = to_fixed<x_t>(point);
            if (x_t{} < fixed_point && fixed_point < fixed_domain_end) result.push_back(fixed_point);
        }
        auto const duplicates = std::ranges::unique(result);
        result.erase(duplicates.begin(), duplicates.end());
        return result;
    }

    // converts a valid domain end or throws before any unsafe conversion
    static auto admit_domain_end(scalar_t domain_end) -> x_t
    {
        using enum domain_end_error_reason_t;
        auto const reject = [domain_end](domain_end_error_reason_t reason) {
            throw domain_end_exception_t<scalar_t>{
                domain_end_error_t<scalar_t>{.reason = reason, .domain_end = domain_end}};
        };

        if (!std::isfinite(domain_end)) reject(not_finite);
        if (domain_end <= scalar_t{0}) reject(not_positive);
        if (!fixed_converter_t<x_t>{}.is_representable(domain_end)) reject(not_representable);

        auto const result = to_fixed<x_t>(domain_end);
        if (result == x_t{}) reject(rounds_to_zero);
        return result;
    }
};

template <std::floating_point scalar_t> struct sensitivity_refinement_error_t
{
    scalar_t achieved_error{};
    scalar_t max_error{};

    constexpr auto operator==(sensitivity_refinement_error_t const&) const noexcept -> bool = default;
};

template <std::floating_point scalar_t, is_fixed x_t, typename shaping_error_t> struct gain_compilation_error_t
{
    using detail_t = std::variant<shaping_error_t, sensitivity_refinement_error_t<scalar_t>,
        spline::spline_construction_error_t<x_t>, shaping::critical_point_error_t,
        shaping::curve_evaluation_diagnostic_t<scalar_t>, quadrature::partition_error_t<scalar_t>,
        quadrature::rule_error_t<scalar_t>, quadrature::adaptive_error_t<scalar_t>,
        quadrature::antiderivative_cache_error_t<scalar_t>, quadrature::antiderivative_error_t<scalar_t>,
        spline::curve_target_error_t<scalar_t>, spline::segment_polynomial_error_t<scalar_t, x_t>,
        spline::residual_error_t<scalar_t, x_t>>;

    detail_t detail;

    constexpr auto operator==(gain_compilation_error_t const&) const noexcept -> bool = default;
};

template <typename t_spline_policy_t, typename t_shaped_curve_builder_t, typename t_critical_point_builder_t,
    typename t_gain_target_builder_t, typename t_sensitivity_target_builder_t, typename t_spline_factory_t>
struct gain_compiler_t
{
    using spline_policy_t = t_spline_policy_t;
    using shaped_curve_builder_t = t_shaped_curve_builder_t;
    using critical_point_builder_t = t_critical_point_builder_t;
    using gain_target_builder_t = t_gain_target_builder_t;
    using sensitivity_target_builder_t = t_sensitivity_target_builder_t;
    using spline_factory_t = t_spline_factory_t;

    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using shaping_error_t = shaped_curve_builder_t::error_t;
    using error_t = gain_compilation_error_t<scalar_t, x_t, shaping_error_t>;
    using quality_report_t = spline_policy_t::refinement_report_t;
    using result_t = std::expected<quality_report_t, error_t>;

    static_assert(std::same_as<typename spline_policy_t::spline_t, pipeline_t::gain_t>);

    // The critical point builder cannot reject this domain end, so domain_end_error_t is not a compilation error.
    static_assert(0 < spline_policy_t::domain_end
        && spline_policy_t::domain_end <= (std::numeric_limits<typename x_t::value_t>::max() >> x_t::frac_bits));

    // The spline tolerance is a policy constant, so spline_tolerance_error_t is not a compilation error. Admission
    // throws for an invalid constant, which fails constant evaluation here.
    static_assert(spline::admit_spline_tolerance(scalar_t{spline_policy_t::spline_gain_tolerance}) >= scalar_t{0});

    [[no_unique_address]] shaped_curve_builder_t shape_curve;
    [[no_unique_address]] critical_point_builder_t build_critical_points;
    [[no_unique_address]] gain_target_builder_t build_gain_target;
    [[no_unique_address]] sensitivity_target_builder_t build_sensitivity_target;
    [[no_unique_address]] spline_factory_t build_spline;

    // compiles the authored curve into the runtime gain spline
    //
    // Success returns how well the spline fits the curve. A spline above its tolerance is valid and is not an error.
    auto operator()(pipeline_t::gain_t& gain, model::curves_t const& curves) const -> result_t
    {
        auto const curve_index = static_cast<std::size_t>(curves.active.value());
        auto result = std::optional<result_t>{};
        try
        {
            tuple::visit_at(curves.configs, curve_index,
                [&](auto const& curve_config) { result.emplace(compile_curve(gain, curve_config)); });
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
        return std::move(result).value();
    }

private:
    template <typename curve_config_t>
    auto compile_curve(pipeline_t::gain_t& gain, curve_config_t const& curve_config) const -> result_t
    {
        using config_t = curve_config_t::specific_curve_config_t;
        using curve_t = config_t::curve_t;
        using evaluator_t = curve_t::template evaluator_t<scalar_t>;
        using evaluated_curve_t = shaping::curve_evaluator_t<evaluator_t>;

        auto const domain_end = scalar_t{spline_policy_t::domain_end};
        auto base_curve = evaluated_curve_t{evaluator_t{model::curves::to_params<scalar_t>(curve_config.specific)}};
        auto shaped_result = shape_curve(std::move(base_curve), curve_config.common, domain_end);
        if (!shaped_result) return std::unexpected{error_t{.detail = shaped_result.error()}};
        auto curve = std::move(*shaped_result);
        auto critical_points = build_critical_points(curve, domain_end);

        switch (curve_config.interpretation.value())
        {
            case model::curve_interpretation_t::gain:
                return compile_gain_curve(gain, std::move(curve), std::move(critical_points.spline));
            case model::curve_interpretation_t::sensitivity:
                return compile_sensitivity_curve(gain, std::move(curve), domain_end, std::move(critical_points));
        }

        std::terminate();
    }

    template <typename curve_t>
    auto compile_gain_curve(pipeline_t::gain_t& gain, curve_t curve, std::vector<x_t> spline_points) const -> result_t
    {
        return compile_target(gain, build_gain_target(std::move(curve)), std::move(spline_points));
    }

    template <typename curve_t, typename critical_points_t>
    auto compile_sensitivity_curve(pipeline_t::gain_t& gain, curve_t curve, scalar_t domain_end,
        critical_points_t critical_points) const -> result_t
    {
        auto target = build_sensitivity_target(std::move(curve), domain_end, critical_points.integration);
        if (target.refinement_limited)
        {
            return std::unexpected{error_t{.detail = sensitivity_refinement_error_t<scalar_t>{
                                               .achieved_error = target.achieved_error,
                                               .max_error = target.max_error,
                                           }}};
        }

        return compile_target(gain, std::move(target.target), std::move(critical_points.spline));
    }

    template <typename target_t>
    auto compile_target(pipeline_t::gain_t& gain, target_t target, std::vector<x_t> spline_points) const -> result_t
    {
        auto spline_result
            = build_spline(gain, std::move(target), spline_policy_t::spline_gain_tolerance, std::move(spline_points));
        if (!spline_result) return std::unexpected{error_t{.detail = spline_result.error()}};
        return *std::move(spline_result);
    }
};

} // namespace crv::pipeline::configuration::construction
