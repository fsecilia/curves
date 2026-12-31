// SPDX-License-Identifier: MIT

/// \file
/// \brief conditioned numerical views of authored curves, as gain and transfer
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/quadrature/mean_error.hpp>
#include <crv/quadrature/partition.hpp>
#include <crv/ranges.hpp>
#include <crv/target/curve_target_error.hpp>
#include <crv/target/gain_tolerance_error.hpp>
#include <array>
#include <cmath>
#include <concepts>
#include <optional>
#include <type_traits>
#include <utility>

namespace crv::target {

/// what a target does to motion at one input speed
///
/// Both values describe the same transfer T(x). They are evaluated together because they share most of their work, and
/// so that neither has to be recovered from T(x), which loses its scale near the origin.
template <std::floating_point t_scalar_t> struct target_response_t
{
    using scalar_t = t_scalar_t;

    scalar_t gain; // G(x) = T(x) / x, or its limit at the origin
    scalar_t differential_sensitivity; // S(x) = T'(x)

    constexpr auto operator==(target_response_t const&) const noexcept -> bool = default;
};

/// conditioned target for a gain-authored curve
///
/// A finite gain can still have a cusp or singular derivative at the origin. Interpolating transfer
/// T(x) = x G(x) removes that problem, so Hermite construction works in transfer space.
///
/// Every returned value is finite. An evaluation that cannot produce one throws curve_target_exception_t<scalar_t>.
/// Each result is checked because scalar evaluation of an authored curve may return positive infinity, and because a
/// finite gain does not guarantee a finite product with x.
///
/// The curve owns its input domain. The target checks an input itself only when the curve never sees it. Exceptions
/// from the curve propagate unchanged.
template <typename t_curve_t> struct gain_curve_target_t
{
    using curve_t = t_curve_t;

    curve_t curve;

    /// \throws curve_target_exception_t<scalar_t> if G(x) is not finite
    template <std::floating_point scalar_t> constexpr auto gain(scalar_t x) const -> scalar_t
    {
        return require_finite_result<scalar_t>(curve(x), curve_target_operation_t::gain, x);
    }

    /// \throws curve_target_exception_t<scalar_t> if G(x) or its tangent is not finite
    template <std::floating_point scalar_t> constexpr auto gain(jet_t<scalar_t> x) const -> jet_t<scalar_t>
    {
        return require_finite_result(jet_t<scalar_t>{curve(x)}, curve_target_operation_t::gain_jet, primal(x));
    }

    /// \throws curve_target_exception_t<scalar_t> if G(x) or T(x) is not finite
    template <std::floating_point scalar_t> constexpr auto transfer(scalar_t x) const -> scalar_t
    {
        return require_finite_result(x * gain(x), curve_target_operation_t::transfer, x);
    }

    /// \throws curve_target_exception_t<scalar_t> if G(x), T(x), or a tangent is not finite
    template <std::floating_point scalar_t> constexpr auto transfer(jet_t<scalar_t> x) const -> jet_t<scalar_t>
    {
        constexpr auto operation = curve_target_operation_t::transfer_jet;
        auto const primal_x = primal(x);

        // use limit definition to avoid evaluating gain derivative at origin
        //
        // A gain such as x^alpha, 0 < alpha < 1, has finite f(0) but singular f'(0). Using the product rule there
        // would create 0 * inf -> NaN even though transfer is regular and T'(0) = f(0).
        if (primal_x == scalar_t{0})
        {
            // the curve only sees the coordinate here
            require_finite(tangent(x), curve_target_error_reason_t::input_tangent_not_finite, operation, primal_x);
            return require_finite_result(
                jet_t<scalar_t>{scalar_t{0}, gain(primal_x) * tangent(x)}, operation, primal_x);
        }

        return require_finite_result(x * gain(x), operation, primal_x);
    }

    /// evaluates the gain and the slope of the transfer from one curve evaluation
    ///
    /// The transfer itself is not a result, so its overflow is not a failure here. A slope that is not finite is
    /// reported as the tangent of the transfer jet, which is where the same slope appears.
    ///
    /// \throws curve_target_exception_t<scalar_t> if G(x), its derivative at positive x, or T'(x) is not finite
    template <std::floating_point scalar_t> constexpr auto response(scalar_t x) const -> target_response_t<scalar_t>
    {
        // T'(0) = G(0), as in transfer(), so a singular gain derivative there is never evaluated
        if (x == scalar_t{0})
        {
            auto const limit = gain(x);
            return {.gain = limit, .differential_sensitivity = limit};
        }

        auto const input = jet_t<scalar_t>{x, scalar_t{1}};
        auto const gain_jet = gain(input);
        auto const slope = tangent(input * gain_jet);
        require_finite(
            slope, curve_target_error_reason_t::tangent_not_finite, curve_target_operation_t::transfer_jet, x);
        return {.gain = primal(gain_jet), .differential_sensitivity = slope};
    }
};

template <typename curve_t> gain_curve_target_t(curve_t) -> gain_curve_target_t<curve_t>;

/// constructs a conditioned target for a gain-authored curve
struct gain_curve_target_builder_t
{
    template <typename curve_t> constexpr auto operator()(curve_t curve) const -> gain_curve_target_t<curve_t>
    {
        return {std::move(curve)};
    }
};

/// conditioned target for a sensitivity-authored curve
///
/// Sensitivity f gives transfer T(x) = integral_0^x f(t) dt and gain G(x) = T(x) / x. Near zero, dividing a prefix
/// integral by x would magnify its absolute error. mean_integrand() evaluates the same gain as a mean instead and
/// reuses the adaptive prefix cache. Transfer is rebuilt as x * G(x), while its tangent is f(x).
///
/// Every returned value is finite. The antiderivative guarantees that for the gain and for f(x), and rejects invalid
/// coordinates. The target checks only what it computes itself, and the input tangent that the antiderivative never
/// sees. A failure there throws curve_target_exception_t<scalar_t>. Exceptions from the antiderivative propagate
/// unchanged.
///
/// If the antiderivative was built for a known first query, its mean was not assessed at positive coordinates before
/// that. The target rejects those instead of returning a gain of unknown accuracy. The origin is always valid.
template <typename t_antiderivative_t> struct sensitivity_curve_target_t
{
    using antiderivative_t = t_antiderivative_t;
    using scalar_t = antiderivative_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;

    antiderivative_t antiderivative;
    scalar_t first_query = 0; // zero accepts every coordinate

    /// \throws curve_target_exception_t<scalar_t> if x is positive but before the first query
    constexpr auto gain(scalar_t x) const -> scalar_t
    {
        admit_coordinate(curve_target_operation_t::gain, x);
        return antiderivative.mean_integrand(x);
    }

    /// \throws curve_target_exception_t<scalar_t> if x is positive but before the first query, or if T(x) is not finite
    constexpr auto transfer(scalar_t x) const -> scalar_t
    {
        constexpr auto operation = curve_target_operation_t::transfer;
        admit_coordinate(operation, x);
        return require_finite_result(x * antiderivative.mean_integrand(x), operation, x);
    }

    /// \throws curve_target_exception_t<scalar_t> if x is positive but before the first query, or if the input tangent,
    /// T(x), or the resulting tangent is not finite
    constexpr auto transfer(jet_t x) const -> jet_t
    {
        constexpr auto operation = curve_target_operation_t::transfer_jet;
        auto const primal_x = primal(x);
        require_finite(tangent(x), curve_target_error_reason_t::input_tangent_not_finite, operation, primal_x);
        admit_coordinate(operation, primal_x);

        auto const gain = antiderivative.mean_integrand(primal_x);
        auto const result = jet_t{primal_x * gain, antiderivative.derivative(primal_x) * tangent(x)};
        return require_finite_result(result, operation, primal_x);
    }

    /// evaluates the gain and the slope of the transfer from one integral evaluation
    ///
    /// The slope is the authored sensitivity itself. The antiderivative guarantees that both values are finite.
    ///
    /// \throws curve_target_exception_t<scalar_t> if x is positive but before the first query
    constexpr auto response(scalar_t x) const -> target_response_t<scalar_t>
    {
        admit_coordinate(curve_target_operation_t::gain, x);
        return {.gain = antiderivative.mean_integrand(x), .differential_sensitivity = antiderivative.derivative(x)};
    }

private:
    /// rejects a positive coordinate before the first query, and names the operation that asked for it
    constexpr auto admit_coordinate(curve_target_operation_t operation, scalar_t x) const -> void
    {
        if (scalar_t{0} < x && x < first_query)
        {
            throw curve_target_exception_t<scalar_t>{
                curve_target_error_t<scalar_t>{.reason = curve_target_error_reason_t::coordinate_before_first_query,
                    .operation = operation,
                    .coordinate = x}};
        }
    }
};

template <typename antiderivative_t>
sensitivity_curve_target_t(antiderivative_t) -> sensitivity_curve_target_t<antiderivative_t>;

/// converts gain error tolerance to quadrature area tolerance
///
/// Quadrature splits the global area tolerance by interval width and preserves that split during bisection. For domain
/// [0, X], epsilon_T = X * epsilon_G keeps prefix error near a * epsilon_G for a prefix of length a. Dividing by a
/// leaves the cached mean on the requested gain-error scale.
///
/// The result is always finite and positive, as adaptive construction requires. The domain end is checked first, so an
/// invalid one is reported as such rather than as the invalid tolerance it would produce.
///
/// \throws quadrature::partition_exception_t<scalar_t> if the domain end is not finite and positive
/// \throws gain_tolerance_exception_t<scalar_t> if the gain tolerance, or its product with the domain end, is not
/// finite and positive
template <std::floating_point scalar_t>
constexpr auto gain_tolerance_to_integral_tolerance(scalar_t domain_end, scalar_t gain_tolerance) -> scalar_t
{
    using enum gain_tolerance_error_reason_t;
    auto const reject = [=] [[noreturn]] (gain_tolerance_error_reason_t reason) {
        throw gain_tolerance_exception_t<scalar_t>{gain_tolerance_error_t<scalar_t>{
            .reason = reason, .domain_end = domain_end, .gain_tolerance = gain_tolerance}};
    };

    quadrature::require_domain_end(domain_end);
    if (!std::isfinite(gain_tolerance)) reject(gain_tolerance_not_finite);
    if (gain_tolerance <= scalar_t{0}) reject(gain_tolerance_not_positive);

    auto const result = domain_end * gain_tolerance;
    if (!std::isfinite(result)) reject(integral_tolerance_not_finite);
    if (result == scalar_t{0}) reject(integral_tolerance_rounds_to_zero);
    return result;
}

/// sensitivity-target construction result
///
/// Hitting a refinement limit does not discard the target. The receipt records whether every interval reached the
/// requested tolerance or noise floor.
template <typename t_target_t> struct sensitivity_curve_target_result_t
{
    using target_t = t_target_t;
    using scalar_t = target_t::scalar_t;

    target_t target;
    scalar_t achieved_error;
    scalar_t max_error;
    bool refinement_limited = false;

    /// largest gain error that limited intervals are estimated to cause; present only if any interval is limited
    ///
    /// Gain is the mean of the sensitivity, so this is the receipt's limited mean error.
    std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error{};
};

namespace detail {

// constructs the conditioned target and forwards the quadrature receipt
template <typename antiderivative_t, typename integration_result_t>
auto make_sensitivity_target(integration_result_t&& result, typename antiderivative_t::scalar_t first_query = 0)
    -> sensitivity_curve_target_result_t<sensitivity_curve_target_t<antiderivative_t>>
{
    return {
        .target = sensitivity_curve_target_t<antiderivative_t>{.antiderivative = std::move(result.antiderivative),
            .first_query = first_query},
        .achieved_error = result.receipt.achieved_error,
        .max_error = result.receipt.max_error,
        .refinement_limited = result.receipt.refinement_limited,
        .limited_gain_error = result.receipt.limited_mean_error,
    };
}

} // namespace detail

/// constructs a sensitivity target by adaptively integrating the authored sensitivity curve
///
/// The domain end and gain tolerance are checked before the factory is called, as described by
/// gain_tolerance_to_integral_tolerance. The factory checks the critical points and depth limit.
template <typename t_antiderivative_factory_t> struct sensitivity_curve_target_builder_t
{
    using antiderivative_factory_t = t_antiderivative_factory_t;
    using scalar_t = antiderivative_factory_t::scalar_t;

    [[no_unique_address]] antiderivative_factory_t build_antiderivative;
    scalar_t gain_tolerance;
    int_t depth_limit;

    template <typename curve_t>
    using antiderivative_t = antiderivative_factory_t::template antiderivative_t<std::remove_cvref_t<curve_t>>;

    template <typename curve_t> using target_t = sensitivity_curve_target_t<antiderivative_t<curve_t>>;
    template <typename curve_t> using result_t = sensitivity_curve_target_result_t<target_t<curve_t>>;

    template <typename curve_t> auto operator()(curve_t curve, scalar_t domain_end) const -> result_t<curve_t>
    {
        auto const integral_tolerance = gain_tolerance_to_integral_tolerance(domain_end, gain_tolerance);
        auto result = build_antiderivative(std::move(curve), domain_end, integral_tolerance, depth_limit);
        return detail::make_sensitivity_target<antiderivative_t<curve_t>>(std::move(result));
    }

    template <typename curve_t>
    auto operator()(curve_t curve, scalar_t domain_end, compatible_range<scalar_t> auto const& critical_points) const
        -> result_t<curve_t>
    {
        auto const integral_tolerance = gain_tolerance_to_integral_tolerance(domain_end, gain_tolerance);
        auto result
            = build_antiderivative(std::move(curve), domain_end, integral_tolerance, critical_points, depth_limit);
        return detail::make_sensitivity_target<antiderivative_t<curve_t>>(std::move(result));
    }
};

/// constructs a sensitivity target from a monotone authored curve
///
/// The area tolerance is scaled by the domain end. The residual audit uses the gain tolerance directly, because
/// gain is the mean of the authored sensitivity. Both paths produce the same conditioned target type.
///
/// \pre the curve is monotone between the one-sided endpoints of each partition interval
template <typename t_antiderivative_factory_t> struct monotone_sensitivity_curve_target_builder_t
{
    using antiderivative_factory_t = t_antiderivative_factory_t;
    using scalar_t = antiderivative_factory_t::scalar_t;

    [[no_unique_address]] antiderivative_factory_t build_antiderivative;
    scalar_t gain_tolerance;
    scalar_t first_query; // smallest positive coordinate at which the target will be used
    int_t depth_limit;

    template <typename curve_t>
    using antiderivative_t = antiderivative_factory_t::template antiderivative_t<std::remove_cvref_t<curve_t>>;

    template <typename curve_t> using target_t = sensitivity_curve_target_t<antiderivative_t<curve_t>>;
    template <typename curve_t> using result_t = sensitivity_curve_target_result_t<target_t<curve_t>>;

    template <typename curve_t> auto operator()(curve_t curve, scalar_t domain_end) const -> result_t<curve_t>
    {
        return (*this)(std::move(curve), domain_end, std::array<scalar_t, 0>{});
    }

    template <typename curve_t>
    auto operator()(curve_t curve, scalar_t domain_end, compatible_range<scalar_t> auto const& critical_points) const
        -> result_t<curve_t>
    {
        auto const integral_tolerance = gain_tolerance_to_integral_tolerance(domain_end, gain_tolerance);
        auto result = build_antiderivative(std::move(curve), domain_end, integral_tolerance, gain_tolerance,
            first_query, critical_points, depth_limit);
        return detail::make_sensitivity_target<antiderivative_t<curve_t>>(std::move(result), first_query);
    }
};

} // namespace crv::target
