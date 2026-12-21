// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for antiderivative construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/compensated_accumulator.hpp>
#include <crv/quadrature/adaptive_integration_receipt.hpp>
#include <crv/quadrature/antiderivative.hpp>
#include <crv/quadrature/construction/adaptive_integrator.hpp>
#include <crv/quadrature/construction/antiderivative_cache_builder.hpp>
#include <crv/quadrature/construction/bisector.hpp>
#include <crv/quadrature/construction/stack_seeder.hpp>
#include <crv/quadrature/construction/subdivider.hpp>
#include <crv/quadrature/integral.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/quadrature/rules.hpp>
#include <array>
#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

namespace crv::quadrature {
namespace detail {

template <typename rule_t, typename integrand_t, typename scalar_t>
concept quadrature_rule_for = std::same_as<typename rule_t::scalar_t, scalar_t> && classifies_geometry<rule_t, scalar_t>
    && requires(rule_t const& rule, integrand_t const& integrand, scalar_t value) {
           typename rule_t::scalar_t;
           typename rule_t::estimate_t;
           { rule.estimate(value, value, integrand) } -> std::same_as<typename rule_t::estimate_t>;
           { rule.integrate(value, value, integrand) } -> std::same_as<scalar_t>;
           { rule.average(value, value, integrand) } -> std::same_as<scalar_t>;
       };

template <typename integrand_t, typename rule_t> struct factory_result_t
{
    using antiderivative_t
        = quadrature::antiderivative_t<quadrature::integral_t<std::remove_cvref_t<integrand_t>, rule_t>>;
    using receipt_t = adaptive_integration_receipt_t<typename rule_t::scalar_t>;

    antiderivative_t antiderivative;
    receipt_t receipt;
};

// Combines the integrand and rule once. The composition root decides whether the construction view records samples.
template <typename integrand_t, typename rule_t, typename... refinement_args_t>
auto construct_antiderivative(integrand_t&& integrand, rule_t&& rule, auto const& integrate, auto const& prepare,
    typename rule_t::scalar_t domain_end, typename rule_t::scalar_t tolerance, int_t depth_limit,
    auto const& critical_points, refinement_args_t const&... refinement_args) -> factory_result_t<integrand_t, rule_t>
{
    using integral_t = quadrature::integral_t<std::remove_cvref_t<integrand_t>, rule_t>;
    auto integral = integral_t{std::move(integrand), std::move(rule)};
    auto integration
        = integrate(prepare(integral), domain_end, tolerance, depth_limit, critical_points, refinement_args...);
    using result_t = factory_result_t<integrand_t, rule_t>;
    return result_t{
        .antiderivative = typename result_t::antiderivative_t{std::move(integral), std::move(integration.cache)},
        .receipt = integration.receipt,
    };
}

} // namespace detail

/// constructs antiderivatives using the production adaptive quadrature graph
template <std::floating_point t_scalar_t,
    typename t_cache_builder_factory_t
    = construction::antiderivative_cache_builder_factory_t<t_scalar_t, compensated_accumulator_t<t_scalar_t>>>
class antiderivative_factory_t
{
    using refinement_predicate_t = construction::refinement_predicate_t<t_scalar_t>;
    using bisector_t = construction::bisector_t;
    using subdivider_t
        = construction::subdivider_t<construction::segment_t<t_scalar_t>, refinement_predicate_t, bisector_t>;
    using stack_seeder_t = construction::stack_seeder_t<t_scalar_t>;
    using integrator_t
        = construction::adaptive_integrator_t<t_scalar_t, t_cache_builder_factory_t, subdivider_t, stack_seeder_t>;

    static constexpr auto default_depth_limit = int_t{64};

public:
    using scalar_t = t_scalar_t;
    using cache_builder_factory_t = t_cache_builder_factory_t;
    using default_rule_t = rules::gauss_kronrod_t<scalar_t>;
    using receipt_t = adaptive_integration_receipt_t<scalar_t>;

    template <typename integrand_t, typename rule_t = default_rule_t>
    using antiderivative_t = detail::factory_result_t<integrand_t, rule_t>::antiderivative_t;

    template <typename integrand_t, typename rule_t = default_rule_t>
    using result_t = detail::factory_result_t<integrand_t, rule_t>;

    antiderivative_factory_t()
        requires std::default_initializable<cache_builder_factory_t>
        : antiderivative_factory_t{cache_builder_factory_t{}}
    {}

    /// substitutes the cache builder factory for construction instrumentation
    explicit antiderivative_factory_t(cache_builder_factory_t cache_builder_factory)
        : integrator_{std::move(cache_builder_factory),
              subdivider_t{.should_refine = refinement_predicate_t{}, .bisect = bisector_t{}}, stack_seeder_t{}}
    {}

    template <typename integrand_t, typename rule_t = default_rule_t>
        requires detail::quadrature_rule_for<rule_t, std::remove_cvref_t<integrand_t>, scalar_t>
    [[nodiscard]] auto operator()(integrand_t integrand, scalar_t domain_end, scalar_t tolerance,
        int_t depth_limit = default_depth_limit, rule_t rule = {}) const -> result_t<integrand_t, rule_t>
    {
        return (*this)(
            std::move(integrand), domain_end, tolerance, std::array<scalar_t, 0>{}, depth_limit, std::move(rule));
    }

    /// integrates over [0, domain_end], with a segment boundary at each critical point
    ///
    /// \throws adaptive_argument_exception_t<scalar_t> before evaluating the integrand if the tolerance is not finite
    /// and positive, or the depth limit is negative
    /// \throws partition_exception_t<scalar_t> before evaluating the integrand if the domain or critical points are
    /// invalid
    /// \throws rule_exception_t<scalar_t> if the default rule cannot produce a valid result over some interval
    /// \throws adaptive_exception_t<scalar_t> if a segment cannot be assessed, because it has no interior midpoint or
    /// the rule's samples of it are unresolved, if rule results cannot be combined, or if a substituted rule returns an
    /// invalid one. An unassessable seed is rejected before its integrand is sampled.
    /// \throws antiderivative_cache_exception_t<scalar_t> if adding accepted segments overflows the total area or error
    template <typename integrand_t, critical_point_range<scalar_t> critical_points_t, typename rule_t = default_rule_t>
        requires detail::quadrature_rule_for<rule_t, std::remove_cvref_t<integrand_t>, scalar_t>
    [[nodiscard]] auto operator()(integrand_t integrand, scalar_t domain_end, scalar_t tolerance,
        critical_points_t const& critical_points, int_t depth_limit = default_depth_limit, rule_t rule = {}) const
        -> result_t<integrand_t, rule_t>
    {
        return detail::construct_antiderivative(std::move(integrand), std::move(rule), integrator_, std::identity{},
            domain_end, tolerance, depth_limit, critical_points);
    }

private:
    integrator_t integrator_;
};

} // namespace crv::quadrature
