// SPDX-License-Identifier: MIT

/// \file
/// \brief cached antiderivative and conditioned integrand-prefix evaluation using adaptive quadrature
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/quadrature/antiderivative_cache.hpp>
#include <crv/quadrature/antiderivative_error.hpp>
#include <cmath>
#include <utility>

namespace crv::quadrature {

/// antiderivative, yielding a 1-jet via an accumulation function
///
/// Queries accept finite coordinates in the closed cached domain. Anything else is invalid input, and is rejected
/// before the cache, rule, or integrand is used.
///
/// Every returned value is finite. A query that cannot produce one throws antiderivative_exception_t<scalar_t>. Finite
/// prefixes and residuals do not guarantee that, because combining them can overflow. Such a failure describes the
/// computation, not the exact result, and is reported rather than repaired. A finite result is not evidence of
/// accuracy.
///
/// Exceptions from the integral propagate unchanged.
///
/// A query between cache boundaries combines the cached prefix at the previous boundary a with a residual integral or
/// mean over [a, x]. The residual is never assessed adaptively, whatever its geometry. A cached segment that was
/// assessed when it was built does not certify a fresh subinterval of it, and no error estimate accompanies a residual.
///
/// A narrow residual's samples may be unresolved; see gauss_kronrod_t::resolves(). That is routine, because cache
/// boundaries and spline knots can lie a few steps apart, so queries do not reject it, substitute an endpoint, or use a
/// different prefix. Its effect is limited instead by what the residual contributes:
///
/// - In exact arithmetic, with positive weights normalized to one and samples inside [a, x], the true mean and the
///   rule's mean both lie within the integrand's range on [a, x]. Their difference is at most the integrand's
///   oscillation there. The rule also rounds its values, weights, accumulation and scaling, so this is conditional, not
///   a bound on the floating result. Zero oscillation does not make the floating mean exact.
/// - F(x) adds the residual integral to the prefix, so an error delta in the residual mean changes F(x) by
///   (x - a) delta.
/// - For mean_integrand() with a > 0, hold the cached prefix and the represented ratio r = round(a/x) fixed. In exact
///   arithmetic, changing the residual mean by delta changes the blend below by (1 - r) delta. The rounding of the
///   ratio, the blend's own roundoff and the scaling of the prefix add to that separately.
/// - The first residual, [0, x], has no such attenuation: its mean is the result.
///
/// None of this is an error certificate for a query. It needs a quantitative bound on the integrand's variation, which
/// no evaluator supplies. Design measurements on production sensitivity curves found algebraic attenuation near 1e-29
/// relative or smaller and final gain differences up to 2.3e-16 relative; those are observations, not guarantees for
/// arbitrary integrands. Production queries use coordinates from a normal fixed grid. Generic and NAST queries can be
/// subnormal, where scaled rule operations keep their existing half-width underflow limitation.
template <typename t_integral_t> class antiderivative_t
{
public:
    using integral_t = t_integral_t;
    using scalar_t = integral_t::scalar_t;
    using jet_t = jet_t<scalar_t>;
    using cache_t = antiderivative_cache_t<scalar_t>;

    constexpr antiderivative_t(integral_t integral, cache_t cache) noexcept
        : integral_{std::move(integral)}, cache_{std::move(cache)}
    {}

    /// evaluates accumulation function with a scalar, returning F(x)
    ///
    /// \throws antiderivative_exception_t<scalar_t> if x is outside the domain or F(x) is not finite
    constexpr auto operator()(scalar_t x) const -> scalar_t
    {
        constexpr auto operation = operation_t::integral;
        admit_coordinate(operation, x);
        return integrate(operation, x);
    }

    /// evaluates F(x) and derivative f(x) with a jet
    ///
    /// F(x) is the nearest cached prefix plus a local residual integral. Its derivative is the original integrand
    /// evaluated directly. The integrand must be finite even when the input tangent is zero.
    ///
    /// \throws antiderivative_exception_t<scalar_t> if x is outside the domain, its tangent is not finite, or F(x),
    /// f(x), or the resulting tangent is not finite
    constexpr auto operator()(jet_t x) const -> jet_t
    {
        constexpr auto operation = operation_t::jet;
        auto const primal_x = primal(x);
        auto const tangent_x = tangent(x);
        admit_coordinate(operation, primal_x);
        require(std::isfinite(tangent_x), reason_t::input_tangent_not_finite, operation, primal_x);

        auto const integral = integrate(operation, primal_x);
        auto const result_tangent = evaluate_integrand(operation, primal_x) * tangent_x;
        require(std::isfinite(result_tangent), reason_t::tangent_not_finite, operation, primal_x);
        return jet_t{integral, result_tangent};
    }

    /// evaluates the derivative of the antiderivative, which is the retained integrand
    ///
    /// \throws antiderivative_exception_t<scalar_t> if x is outside the domain or f(x) is not finite
    constexpr auto derivative(scalar_t x) const -> scalar_t
    {
        constexpr auto operation = operation_t::derivative;
        admit_coordinate(operation, x);
        return evaluate_integrand(operation, x);
    }

    /// evaluates mean integrand over [0, x]
    ///
    /// Directly computing F(x) / x would magnify fixed absolute integration error near zero. Let a be the previous
    /// cached boundary, g_a = F(a) / a, and m(a,x) the mean over the uncached remainder. Then
    ///
    ///     G(x) = m(a,x) + (a/x) * (g_a - m(a,x)).
    ///
    /// Since a/x is in [0,1], this stays well conditioned. In the first interval a == 0, so only the residual mean is
    /// needed. At x == 0, the continuous mean is f(0).
    ///
    /// The result lies between the two means, but their difference can still overflow when they have opposite signs.
    ///
    /// \throws antiderivative_exception_t<scalar_t> if x is outside the domain, or the prefix mean, the result, or f(0)
    /// at the origin is not finite
    constexpr auto mean_integrand(scalar_t x) const -> scalar_t
    {
        constexpr auto operation = operation_t::mean;
        admit_coordinate(operation, x);

        if (x == scalar_t{0}) return evaluate_integrand(operation, x);

        auto const cached = cache_.lookup(x);

        // exact cache boundary needs no residual evaluation
        if (x == cached.boundary) return prefix_mean(operation, x, cached);

        auto const residual_mean = integral_.average(cached.boundary, x);
        if (cached.boundary == scalar_t{0}) return finite_mean(operation, x, residual_mean);

        // a residual mean that is not finite leaves the sum nonfinite too, so checking the result covers both
        auto const cached_prefix_mean = prefix_mean(operation, x, cached);
        auto const prefix_fraction = cached.boundary / x;
        return finite_mean(operation, x, residual_mean + prefix_fraction * (cached_prefix_mean - residual_mean));
    }

    /// right edge of the cached domain
    constexpr auto domain_end() const noexcept -> scalar_t { return cache_.domain_end(); }

    /// number of accepted quadrature segments
    constexpr auto segment_count() const noexcept -> int_t { return cache_.segment_count(); }

private:
    using operation_t = antiderivative_operation_t;
    using reason_t = antiderivative_error_reason_t;

    /// establishes the cache lookup precondition
    constexpr auto admit_coordinate(operation_t operation, scalar_t x) const -> void
    {
        require(std::isfinite(x), reason_t::coordinate_not_finite, operation, x);
        require(cache_.contains(x), reason_t::coordinate_outside_domain, operation, x);
    }

    constexpr auto integrate(operation_t operation, scalar_t x) const -> scalar_t
    {
        auto const cached = cache_.lookup(x);
        auto const residual = integral_.integrate(cached.boundary, x);

        // the prefix is finite, so a residual that is not leaves the sum nonfinite too
        auto const result = cached.cumulative_sum + residual;
        require(std::isfinite(result), reason_t::integral_not_finite, operation, x);
        return result;
    }

    constexpr auto evaluate_integrand(operation_t operation, scalar_t x) const -> scalar_t
    {
        auto const result = integral_.evaluate_integrand(x);
        require(std::isfinite(result), reason_t::integrand_not_finite, operation, x);
        return result;
    }

    /// divides a cached prefix by its nonzero boundary, which may be small enough to overflow
    static constexpr auto prefix_mean(operation_t operation, scalar_t x, cache_t::lookup_result_t const& cached)
        -> scalar_t
    {
        auto const result = cached.cumulative_sum / cached.boundary;
        require(std::isfinite(result), reason_t::prefix_mean_not_finite, operation, x);
        return result;
    }

    static constexpr auto finite_mean(operation_t operation, scalar_t x, scalar_t mean) -> scalar_t
    {
        require(std::isfinite(mean), reason_t::mean_not_finite, operation, x);
        return mean;
    }

    static constexpr auto require(bool valid, reason_t reason, operation_t operation, scalar_t x) -> void
    {
        if (valid) return;
        throw antiderivative_exception_t<scalar_t>{
            antiderivative_error_t<scalar_t>{.reason = reason, .operation = operation, .coordinate = x}};
    }

    integral_t integral_;
    cache_t cache_;
};

} // namespace crv::quadrature
