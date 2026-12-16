// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/model/shaping/transitions/concepts.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <expected>
#include <limits>
#include <optional>
#include <utility>

namespace crv::shaping::transforms {

enum class limiter_error_t : uint8_t
{
    bound_not_finite,
    bound_negative,
    delta_y_not_finite,
    delta_y_negative,
    zero_bound_requires_zero_delta_y,
    positive_bound_requires_positive_delta_y,
    upper_delta_y_not_below_bound,
    upper_support_not_representable,
    lower_support_not_representable,
    transition_half_integral_not_finite,
    transition_half_integral_not_positive,
    log_half_width_not_finite,
    log_half_width_not_positive,
    log_support_not_finite,
};

namespace detail {

enum class limiter_side_t : uint8_t
{
    lower,
    upper,
};

/// lower or upper limiter with compact log-output transition support
///
/// This is the familiar soft-knee limiter with deflection at the knee specified in linear space, a pluggable unit
/// transition function, selectable direction, and support for evaluating jets.
///
/// For raw output y and limited output L(y), let z = log(y), B = log(bound), and let H be the unit transition with
/// antiderivative J(u) = integral_0^u H(t) dt. The limiter smooths log-log slope:
///
///     d log(L) / d log(y) = H(u)
///
/// over the support z in [B - w, B + w]. For a lower limiter,
///
///     u = (z - (B - w)) / (2w),       L(y) = bound * exp( 2w J(u)),
///
/// while an upper limiter reverses the transition:
///
///     u = ((B + w) - z) / (2w),       L(y) = bound * exp(-2w J(u)).
///
/// Outside the support the map is exactly plateau or identity. Transitions are normalized so J(0) = 0 and J(1) = 1/2,
/// making those formulas meet both exterior pieces exactly.
///
/// delta_y specifies the linear output deflection at y = bound, where u = 1/2:
///
///     upper: L(bound) = bound - delta_y
///     lower: L(bound) = bound + delta_y
///
/// Therefore, with J_half = J(1/2),
///
///     upper: w = -log(1 - delta_y / bound) / (2 J_half)
///     lower: w =  log(1 + delta_y / bound) / (2 J_half)
///
/// Differentiation gives dL/dy = L(y) / y * H(u), which is the multiplier used for jet tangents.
///
/// A linear \(C^0\) transition reduces to the conventional quadratic soft-knee limiter in log-output space.
template <std::floating_point t_scalar_t, typename t_transition_t, limiter_side_t side>
    requires transitions::is_transition<t_transition_t, t_scalar_t>
class limiter_t
{
    using scalar_t = t_scalar_t;
    using transition_t = t_transition_t;
    using jet_t = crv::jet_t<scalar_t>;

    enum class region_t : uint8_t
    {
        plateau,
        transition,
        identity,
    };

    struct log_support_t
    {
        scalar_t log_bound;
        scalar_t half_width;
        scalar_t lower_log;
        scalar_t upper_log;
    };

    using construction_error_t = limiter_error_t;
    using construction_result_t = std::expected<limiter_t, construction_error_t>;

public:
    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;
    using exception_t = curve_evaluation_exception_t<scalar_t>;

    [[nodiscard]] static auto construct(scalar_t bound, scalar_t delta_y, transition_t transition)
        -> construction_result_t
    {
        if (!std::isfinite(bound)) return std::unexpected{construction_error_t::bound_not_finite};
        if (bound < scalar_t{0}) return std::unexpected{construction_error_t::bound_negative};
        if (!std::isfinite(delta_y)) return std::unexpected{construction_error_t::delta_y_not_finite};
        if (delta_y < scalar_t{0}) return std::unexpected{construction_error_t::delta_y_negative};

        if (bound == scalar_t{0})
        {
            if (delta_y != scalar_t{0})
            {
                return std::unexpected{construction_error_t::zero_bound_requires_zero_delta_y};
            }
            return limiter_t{bound, std::move(transition), std::nullopt, scalar_t{0}, scalar_t{0}};
        }

        if (delta_y == scalar_t{0})
        {
            return std::unexpected{construction_error_t::positive_bound_requires_positive_delta_y};
        }
        if constexpr (side == limiter_side_t::upper)
        {
            if (delta_y >= bound) return std::unexpected{construction_error_t::upper_delta_y_not_below_bound};
        }
        else
        {
            auto const max = std::numeric_limits<scalar_t>::max();
            if (delta_y > max - bound) return std::unexpected{construction_error_t::lower_support_not_representable};
        }

        auto const half_integral = transition.antiderivative(scalar_t{0.5});
        if (!std::isfinite(half_integral))
        {
            return std::unexpected{construction_error_t::transition_half_integral_not_finite};
        }
        if (half_integral <= scalar_t{0})
        {
            return std::unexpected{construction_error_t::transition_half_integral_not_positive};
        }

        auto const half_width = derive_half_width(bound, delta_y, half_integral);
        if (!std::isfinite(half_width)) return std::unexpected{construction_error_t::log_half_width_not_finite};
        if (half_width <= scalar_t{0}) return std::unexpected{construction_error_t::log_half_width_not_positive};
        if constexpr (side == limiter_side_t::lower)
        {
            if (half_width > maximum_representable_lower_half_width(bound))
            {
                return std::unexpected{construction_error_t::lower_support_not_representable};
            }
        }

        auto const log_bound = std::log(bound);
        auto const lower_log = log_bound - half_width;
        auto const upper_log = log_bound + half_width;
        if (!std::isfinite(log_bound) || !std::isfinite(lower_log) || !std::isfinite(upper_log))
        {
            return std::unexpected{construction_error_t::log_support_not_finite};
        }

        auto const lower = std::exp(lower_log);
        auto const upper = std::exp(upper_log);
        if constexpr (side == limiter_side_t::lower)
        {
            if (!std::isfinite(upper))
            {
                return std::unexpected{construction_error_t::lower_support_not_representable};
            }
        }
        else
        {
            // reject the rounded log boundary even if exp rounds back into range
            if (!std::isfinite(upper) || upper_log >= std::log(std::numeric_limits<scalar_t>::max()))
            {
                return std::unexpected{construction_error_t::upper_support_not_representable};
            }
        }

        return limiter_t{bound, std::move(transition),
            log_support_t{
                .log_bound = log_bound,
                .half_width = half_width,
                .lower_log = lower_log,
                .upper_log = upper_log,
            },
            lower, upper};
    }

    [[nodiscard]] auto operator()(scalar_t output) const -> scalar_t
    {
        auto const region = classify(output);
        if (region == region_t::plateau) return bound_;
        if (region == region_t::identity) return output;
        return transition_value_from_output(output);
    }

    [[nodiscard]] auto operator()(jet_t output) const -> jet_t
    {
        auto const value = primal(output);
        auto const region = classify(value);
        if (region == region_t::plateau) return jet_t{bound_};
        if (region == region_t::identity) return output;

        auto const log_output = std::log(value);
        auto const u = normalized_coordinate(log_output);
        auto const limited = transition_value_from_u(u);
        auto const multiplier = limited / value * transition_.value(u);
        return {limited, tangent(output) * multiplier};
    }

    /// limits a curve evaluated at input
    ///
    /// The curve must return a nonnegative result. Positive infinity means the curve overflowed. That lies beyond the
    /// finite support, so an upper limiter returns its bound and a lower limiter passes the infinity on.
    ///
    /// Throws exception_t if the transition arithmetic gives a nonfinite result. Exceptions from the curve and from the
    /// transition propagate unchanged. An upper limiter with a zero bound never evaluates the curve.
    template <typename curve_t> [[nodiscard]] auto apply(curve_t const& curve, scalar_t input) const -> scalar_t
    {
        if (!support_)
        {
            if constexpr (side == limiter_side_t::upper) return bound_;
            return curve(input);
        }

        auto const output = curve(input);
        auto const limited = (*this)(output);

        // the curve's own overflow is the only infinity that may pass
        if (output != std::numeric_limits<scalar_t>::infinity()) validate_primal(limited, input);
        return limited;
    }

    /// limits a curve and its derivative evaluated at input
    ///
    /// The curve must return a finite jet. Its scalar result decides the region first, so a plateau never requests a
    /// derivative, which may not exist there. Failures are reported as they are for scalars.
    template <typename curve_t> [[nodiscard]] auto apply(curve_t const& curve, jet_t input) const -> jet_t
    {
        if (!support_)
        {
            if constexpr (side == limiter_side_t::upper) return jet_t{bound_};
            return curve(input);
        }

        auto const curve_value = curve(primal(input));
        if (classify(curve_value) == region_t::plateau) return jet_t{bound_};

        auto const limited = (*this)(curve(input));
        validate_primal(primal(limited), primal(input));
        if (!std::isfinite(tangent(limited))) reject(curve_evaluation_error_t::nonfinite_derivative, primal(input));
        return limited;
    }

private:
    constexpr limiter_t(scalar_t bound, transition_t transition, std::optional<log_support_t> support, scalar_t lower,
        scalar_t upper) noexcept
        : bound_{bound}, support_{std::move(support)}, lower_{lower}, upper_{upper}, transition_{std::move(transition)}
    {}

    static auto validate_primal(scalar_t limited, scalar_t input) -> void
    {
        if (std::isnan(limited)) reject(curve_evaluation_error_t::nan, input);
        if (!std::isfinite(limited)) reject(curve_evaluation_error_t::unexpected_positive_infinity, input);
    }

    [[noreturn]] static auto reject(curve_evaluation_error_t reason, scalar_t input) -> void
    {
        throw exception_t{diagnostic_t{
            .reason = reason,
            .operation = curve_evaluation_operation_t::limiter,
            .coordinate = input,
        }};
    }

    [[nodiscard]] static auto derive_half_width(scalar_t bound, scalar_t delta_y, scalar_t half_integral) noexcept
        -> scalar_t
    {
        if constexpr (side == limiter_side_t::upper)
        {
            return -std::log1p(-delta_y / bound) / (scalar_t{2} * half_integral);
        }

        auto const ratio = delta_y / bound;
        auto const log_ratio_plus_one = std::isfinite(ratio)
            ? std::log1p(ratio)
            : std::log(delta_y) - std::log(bound) + std::log1p(bound / delta_y);
        return log_ratio_plus_one / (scalar_t{2} * half_integral);
    }

    [[nodiscard]] static auto maximum_representable_lower_half_width(scalar_t bound) noexcept -> scalar_t
    {
        auto const max = std::numeric_limits<scalar_t>::max();
        auto const ratio = max / bound;
        if (std::isfinite(ratio)) return std::log(ratio);
        return std::log(max) - std::log(bound);
    }

    [[nodiscard]] auto classify(scalar_t output) const noexcept -> region_t
    {
        assert(output >= scalar_t{0} && "limiter_t: output must be nonnegative");
        if (!support_)
        {
            if constexpr (side == limiter_side_t::upper) return region_t::plateau;
            return region_t::identity;
        }

        if constexpr (side == limiter_side_t::upper)
        {
            if (output <= lower_) return region_t::identity;
            if (output >= upper_) return region_t::plateau;
        }
        else
        {
            if (output <= lower_) return region_t::plateau;
            if (output >= upper_) return region_t::identity;
        }
        return region_t::transition;
    }

    [[nodiscard]] auto normalized_coordinate(scalar_t log_output) const noexcept -> scalar_t
    {
        if constexpr (side == limiter_side_t::upper)
        {
            return (support_->upper_log - log_output) / (scalar_t{2} * support_->half_width);
        }
        return (log_output - support_->lower_log) / (scalar_t{2} * support_->half_width);
    }

    [[nodiscard]] auto transition_value_from_output(scalar_t output) const -> scalar_t
    {
        auto const log_output = std::log(output);
        return transition_value_from_u(normalized_coordinate(log_output));
    }

    [[nodiscard]] auto transition_value_from_u(scalar_t u) const -> scalar_t
    {
        auto const integral = transition_.antiderivative(u);
        auto const exponent = scalar_t{2} * support_->half_width * integral;
        if constexpr (side == limiter_side_t::upper) return bound_ * std::exp(-exponent);

        if (exponent <= std::log(std::numeric_limits<scalar_t>::max())) return bound_ * std::exp(exponent);
        return std::exp(support_->log_bound + exponent);
    }

    scalar_t bound_;
    std::optional<log_support_t> support_;
    scalar_t lower_;
    scalar_t upper_;
    [[no_unique_address]] transition_t transition_;
};

} // namespace detail

template <std::floating_point scalar_t, typename transition_t>
using upper_limiter_t = detail::limiter_t<scalar_t, transition_t, detail::limiter_side_t::upper>;

template <std::floating_point scalar_t, typename transition_t>
using lower_limiter_t = detail::limiter_t<scalar_t, transition_t, detail::limiter_side_t::lower>;

} // namespace crv::shaping::transforms
