// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for monotone antiderivative construction
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/quadrature/construction/evaluation_noise_allowance.hpp>
#include <crv/quadrature/construction/monotone_refinement_policy.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/residual_audit.hpp>
#include <concepts>
#include <utility>

namespace crv::quadrature {
namespace detail {

template <typename rule_t, typename integrand_t, typename scalar_t>
concept monotone_quadrature_rule_for = quadrature_rule_for<rule_t, integrand_t, scalar_t>
    && construction::observes_samples<quadrature::integral_t<integrand_t, rule_t>, scalar_t>;

} // namespace detail

/// constructs an antiderivative with the monotone residual audit
///
/// This composition root retains sampled construction data only. The returned antiderivative has the same type and
/// evaluation behavior as one built by antiderivative_factory_t.
template <std::floating_point t_scalar_t,
    typename t_cache_builder_factory_t
    = construction::antiderivative_cache_builder_factory_t<t_scalar_t, compensated_accumulator_t<t_scalar_t>>>
class monotone_antiderivative_factory_t
{
    using refinement_predicate_t = construction::refinement_predicate_t<t_scalar_t>;
    using bisector_t = construction::bisector_t;
    using interpolant_factory_t = construction::barycentric_interpolant_factory_t<t_scalar_t>;
    using noise_allowance_t = construction::evaluation_noise_allowance_t<t_scalar_t>;
    using origin_allowance_t = construction::origin_allowance_t<t_scalar_t>;
    using parent_audit_t = construction::parent_audit_t<t_scalar_t, interpolant_factory_t, noise_allowance_t>;
    using gap_audit_t = construction::gap_audit_t<t_scalar_t, noise_allowance_t>;
    using residual_audit_t = construction::residual_audit_t<t_scalar_t, parent_audit_t, gap_audit_t>;
    using refinement_policy_t
        = construction::monotone_refinement_policy_t<refinement_predicate_t, noise_allowance_t, residual_audit_t>;
    using subdivider_t
        = construction::subdivider_t<construction::sampled_segment_t<t_scalar_t>, refinement_policy_t, bisector_t>;
    using stack_seeder_t = construction::stack_seeder_t<t_scalar_t>;
    using integrator_t
        = construction::adaptive_integrator_t<t_scalar_t, t_cache_builder_factory_t, subdivider_t, stack_seeder_t>;

    static constexpr auto default_depth_limit = int_t{64};

    // Defensive limit on intervals assessed per construction. Sampled authored profiles need fewer than 400, including
    // small fractional powers. A step that is not a critical point costs about 80, so only a curve with dozens of them,
    // or one that never converges, should reach this. The result is still published, but is reported as limited. Each
    // assessment has a bounded cost, which bounds the whole.
    static constexpr auto assessment_limit = int_t{4096};

public:
    using scalar_t = t_scalar_t;
    using cache_builder_factory_t = t_cache_builder_factory_t;
    using default_rule_t = rules::gauss_kronrod_t<scalar_t>;
    using receipt_t = adaptive_integration_receipt_t<scalar_t>;

    template <typename integrand_t, typename rule_t = default_rule_t>
    using antiderivative_t = detail::factory_result_t<integrand_t, rule_t>::antiderivative_t;

    template <typename integrand_t, typename rule_t = default_rule_t>
    using result_t = detail::factory_result_t<integrand_t, rule_t>;

    monotone_antiderivative_factory_t()
        requires std::default_initializable<cache_builder_factory_t>
        : monotone_antiderivative_factory_t{cache_builder_factory_t{}}
    {}

    /// substitutes the cache builder factory for construction instrumentation
    explicit monotone_antiderivative_factory_t(cache_builder_factory_t cache_builder_factory)
        : integrator_{std::move(cache_builder_factory),
              subdivider_t{.should_refine = refinement_policy_t{.should_refine = refinement_predicate_t{},
                               .allow_noise = noise_allowance_t{},
                               .audit_residual = residual_audit_t{.audit_parent
                                   = parent_audit_t{interpolant_factory_t{}, noise_allowance_t{}},
                                   .audit_gaps = gap_audit_t{noise_allowance_t{}}}},
                  .bisect = bisector_t{},
                  .assessment_limit = assessment_limit},
              stack_seeder_t{}}
    {}

    /// \pre the integrand is monotone over the domain
    template <typename integrand_t, typename rule_t = default_rule_t>
        requires detail::monotone_quadrature_rule_for<rule_t, std::remove_cvref_t<integrand_t>, scalar_t>
    [[nodiscard]] auto operator()(integrand_t integrand, scalar_t domain_end, scalar_t tolerance,
        scalar_t mean_tolerance, int_t depth_limit = default_depth_limit, rule_t rule = {}) const
        -> result_t<integrand_t, rule_t>
    {
        return (*this)(std::move(integrand), domain_end, tolerance, mean_tolerance, std::array<scalar_t, 0>{},
            depth_limit, std::move(rule));
    }

    /// \pre the integrand is monotone on each supplied partition interval between its one-sided endpoints
    /// \throws adaptive_argument_exception_t<scalar_t> before evaluation if either tolerance or the depth limit is
    /// invalid
    /// \throws adaptive_exception_t<scalar_t> if an audit observation is missing or invalid
    template <typename integrand_t, critical_point_range<scalar_t> critical_points_t, typename rule_t = default_rule_t>
        requires detail::monotone_quadrature_rule_for<rule_t, std::remove_cvref_t<integrand_t>, scalar_t>
    [[nodiscard]] auto operator()(integrand_t integrand, scalar_t domain_end, scalar_t tolerance,
        scalar_t mean_tolerance, critical_points_t const& critical_points, int_t depth_limit = default_depth_limit,
        rule_t rule = {}) const -> result_t<integrand_t, rule_t>
    {
        return create(std::move(integrand), domain_end, tolerance, mean_tolerance, origin_allowance_t{},
            critical_points, depth_limit, std::move(rule));
    }

    /// constructs an antiderivative whose means will only be queried at 0 or from first_query on
    ///
    /// Refinement toward the origin stops once it can no longer matter to those queries. See origin_allowance_t. Means
    /// at positive coordinates before first_query can still be evaluated, but their error was never assessed.
    ///
    /// \pre the integrand is monotone on each supplied partition interval between its one-sided endpoints
    /// \throws adaptive_argument_exception_t<scalar_t> before evaluation if either tolerance, the depth limit, or the
    /// first query is invalid
    /// \throws adaptive_exception_t<scalar_t> if an audit observation is missing or invalid
    template <typename integrand_t, critical_point_range<scalar_t> critical_points_t, typename rule_t = default_rule_t>
        requires detail::monotone_quadrature_rule_for<rule_t, std::remove_cvref_t<integrand_t>, scalar_t>
    [[nodiscard]] auto operator()(integrand_t integrand, scalar_t domain_end, scalar_t tolerance,
        scalar_t mean_tolerance, scalar_t first_query, critical_points_t const& critical_points,
        int_t depth_limit = default_depth_limit, rule_t rule = {}) const -> result_t<integrand_t, rule_t>
    {
        return create(std::move(integrand), domain_end, tolerance, mean_tolerance,
            origin_allowance_t{.first_query = first_query}, critical_points, depth_limit, std::move(rule));
    }

private:
    template <typename integrand_t, typename rule_t>
    auto create(integrand_t integrand, scalar_t domain_end, scalar_t tolerance, scalar_t mean_tolerance,
        origin_allowance_t const& origin_allowance, critical_point_range<scalar_t> auto const& critical_points,
        int_t depth_limit, rule_t rule) const -> result_t<integrand_t, rule_t>
    {
        auto const prepare = [](auto& integral) { return construction::sampled_integral_t{integral}; };
        return detail::create_antiderivative(std::move(integrand), std::move(rule), integrator_, prepare, domain_end,
            tolerance, depth_limit, critical_points, mean_tolerance, origin_allowance);
    }

    integrator_t integrator_;
};

} // namespace crv::quadrature
