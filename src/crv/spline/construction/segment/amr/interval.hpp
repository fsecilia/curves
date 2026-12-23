// SPDX-License-Identifier: MIT

/// \file
/// \brief segment AMR unit of work over a subdomain
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/fixed/fixed.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/polynomial.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment/amr/final_endpoint_acceptance.hpp>
#include <crv/spline/construction/segment/amr/residual_estimator.hpp>
#include <crv/spline/construction/segment/amr/transfer_sample.hpp>
#include <crv/spline/construction/segment/local_coordinate.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <expected>
#include <optional>
#include <utility>

namespace crv::spline {

/// geometry and samples of a refinement subdomain
///
/// Fixed-point positions are authoritative. Floating sample positions are derived from these exact positions when the
/// target is sampled.
template <std::floating_point t_scalar_t, is_fixed t_x_t> struct subdomain_t
{
    using scalar_t = t_scalar_t;
    using x_t = t_x_t;

    using jet_t = jet_t<scalar_t>;
    using function_sample_t = function_sample_t<jet_t>;

    x_t left_x;
    x_t midpoint_x;
    x_t right_x;
    function_sample_t left;
    function_sample_t midpoint;
    function_sample_t right;

    constexpr auto width() const noexcept -> x_t { return right_x - left_x; }

    constexpr auto operator==(subdomain_t const&) const noexcept -> bool = default;
};

/// holds a segment that has passed the mandatory acceptance checks and its measured approximation error
///
/// interval_factory_t publishes a residual only when its metric_error, weighted_error, and scale are finite and
/// nonnegative.
///
/// On the final interval, right_gain_slope is the slope that endpoint acceptance returned, which can be zero where the
/// encoded slope is slightly negative. The tangent extender uses it as is.
template <typename segment_t, typename scalar_t, typename t_residual_t> struct interval_approximation_t
{
    using residual_t = t_residual_t;

    segment_t segment;
    scalar_t right_gain_slope;
    residual_t residual;

    constexpr auto operator==(interval_approximation_t const&) const noexcept -> bool = default;
};

/// unit of work over a subdomain
///
/// An absent approximation requires subdivision. It is the ordinary encoding-recovery state and carries no residual.
/// Only accepted approximations may enter the completed pool.
template <typename t_subdomain_t, typename t_segment_t> struct interval_t
{
    using subdomain_t = t_subdomain_t;
    using segment_t = t_segment_t;

    using scalar_t = subdomain_t::scalar_t;
    using residual_t = residual_t<scalar_t>;

    using approximation_t = interval_approximation_t<segment_t, scalar_t, residual_t>;

    subdomain_t subdomain;
    std::optional<approximation_t> approximation;

    constexpr auto operator==(interval_t const&) const noexcept -> bool = default;
};

/// orders mandatory-refinement intervals first, then by residual.weighted_error and exact domain.left_x
///
/// This is a trusted ordering, not a numerical recovery boundary. A NaN weighted error would break strict weak
/// ordering and corrupt the heap, so callers order only intervals published by interval_factory_t, which admits every
/// residual field first. The assertions document that precondition; they do not rank invalid values.
struct interval_priority_less_t
{
    template <typename interval_t>
    constexpr auto operator()(interval_t const& lhs, interval_t const& rhs) const noexcept -> bool
    {
        if (lhs.approximation.has_value() != rhs.approximation.has_value()) return lhs.approximation.has_value();
        if (!lhs.approximation) return lhs.subdomain.left_x < rhs.subdomain.left_x;

        using std::isfinite;
        assert(isfinite(lhs.approximation->residual.weighted_error));
        assert(isfinite(rhs.approximation->residual.weighted_error));

        return std::tie(lhs.approximation->residual.weighted_error, lhs.subdomain.left_x)
            < std::tie(rhs.approximation->residual.weighted_error, rhs.subdomain.left_x);
    }
};

/// creates intervals from subdomains
///
/// The subdomain's samples are already finite, but the cubic computed from them may not be. Each stage's result is
/// checked before the next stage uses it, so the segment factory only sees a finite cubic. A stage that fails throws,
/// because subdividing is a remedy for a polynomial that has no encoding, not for one that was never computed.
///
/// A final interval whose target gain falls at the domain end is a construction error at once. Its extension can't
/// follow that gain, and the target's values there are the same however narrow the interval is.
///
/// This is the only producer of accepted intervals, so it is the publication boundary for residuals. The estimator may
/// be any type, so all three residual fields are admitted as finite and nonnegative here, in declaration order, before
/// the interval is returned. The seeder and refiner rely on that and do not check the fields again.
template <typename t_interval_t, typename segment_factory_t, typename right_gain_slope_calculator_t,
    typename segment_validator_t, typename final_endpoint_acceptance_t, typename approximant_factory_t,
    typename hermite_converter_t, typename local_coordinate_converter_t, typename residual_estimator_t, auto domain_end,
    auto y_limit>
struct interval_factory_t
{
    using interval_t = t_interval_t;

    using scalar_t = interval_t::scalar_t;
    using segment_t = interval_t::segment_t;
    using approximant_t = approximant_factory_t::approximant_t;
    using x_t = approximant_t::x_t;
    using y_t = segment_t::y_t;
    using subdomain_t = interval_t::subdomain_t;
    using approximation_t = interval_t::approximation_t;
    using error_t = segment_factory_t::error_t;
    using result_t = std::expected<interval_t, error_t>;

    static_assert(std::same_as<std::remove_cv_t<decltype(domain_end)>, x_t>);
    static_assert(domain_end > x_t{0});
    static_assert(std::same_as<std::remove_cv_t<decltype(y_limit)>, y_t>);

    [[no_unique_address]] segment_factory_t segment_factory;
    [[no_unique_address]] right_gain_slope_calculator_t calc_right_gain_slope;
    [[no_unique_address]] segment_validator_t validate_segment;
    [[no_unique_address]] final_endpoint_acceptance_t accept_final_endpoint;
    [[no_unique_address]] approximant_factory_t approximant_factory;
    [[no_unique_address]] hermite_converter_t convert_hermite;
    [[no_unique_address]] local_coordinate_converter_t convert_local_coordinate;
    residual_estimator_t estimate_residual;

    /// \throws segment_polynomial_exception_t<scalar_t, x_t> if a normalized tangent or a cubic coefficient is not
    /// finite
    /// \throws residual_exception_t<scalar_t, x_t> if a residual field is not finite and nonnegative
    constexpr auto operator()(auto const& target, subdomain_t const& subdomain) const -> result_t
    {
        using enum segment_polynomial_error_reason_t;

        auto const width_fixed = subdomain.width();
        assert(width_fixed > x_t{0});
        auto const width = from_fixed<scalar_t>(width_fixed);

        // convert transfer-space dT/dx to normalized Hermite dT/dt via dx/dt = width
        auto const local_left_y = jet_t{subdomain.left.y.f, subdomain.left.y.df * width};
        auto const local_right_y = jet_t{subdomain.right.y.f, subdomain.right.y.df * width};
        require_finite_tangents(local_left_y.df, local_right_y.df, subdomain.left_x, subdomain.right_x);

        auto const normalized_cubic = convert_hermite(local_left_y, local_right_y);
        require_finite_coefficients(
            normalized_cubic, normalized_coefficient_not_finite, subdomain.left_x, subdomain.right_x);

        auto const cubic = convert_local_coordinate(normalized_cubic, width);
        require_finite_coefficients(cubic, local_coefficient_not_finite, subdomain.left_x, subdomain.right_x);

        // pass exact left endpoint derivative so final b avoids the normalized-Hermite round trip divide then multiply
        auto segment = segment_factory(cubic, subdomain.left.y.df, width_fixed, subdomain.left_x);
        if (!segment)
        {
            if (segment.error().reason == spline_construction_error_reason_t::segment_not_representable)
            {
                return interval_t{.subdomain = subdomain, .approximation = std::nullopt};
            }
            return std::unexpected{segment.error()};
        }

        // construction also evaluates right endpoint when anchoring final tangent, so prove closed interval
        if (!validate_segment(*segment, width_fixed, subdomain.left_x))
        {
            return interval_t{.subdomain = subdomain, .approximation = std::nullopt};
        }

        auto right_gain_slope = calc_right_gain_slope(segment->unpacked_segment(), width_fixed, subdomain.left_x);

        if (subdomain.right_x == domain_end)
        {
            auto const anchor = (*segment)(subdomain.right_x, subdomain.left_x);
            auto const target_endpoint = final_endpoint_target_t<scalar_t>{
                .gain = subdomain.right.y.f / subdomain.right.x,
                .transfer_derivative = subdomain.right.y.df,
            };
            auto const accepted_slope = accept_final_endpoint(anchor, right_gain_slope, target_endpoint, y_limit);
            if (!accepted_slope)
            {
                switch (accepted_slope.error())
                {
                    case final_endpoint_rejection_t::encoding_not_usable:
                        return interval_t{.subdomain = subdomain, .approximation = std::nullopt};
                    case final_endpoint_rejection_t::target_gain_falls:
                        return std::unexpected{error_t{
                            .reason = spline_construction_error_reason_t::final_gain_decreasing,
                            .left = subdomain.left_x,
                            .right = subdomain.right_x,
                        }};
                }
                std::unreachable();
            }
            right_gain_slope = *accepted_slope;
        }

        auto const measured = estimate_residual(target, approximant_factory(*segment, subdomain.left_x),
            subdomain.left_x, subdomain.midpoint_x, subdomain.right_x);
        auto const residual = admit_residual(measured, subdomain.left_x, subdomain.right_x);

        return interval_t{
            .subdomain = subdomain,
            .approximation
            = approximation_t{.segment = *segment, .right_gain_slope = right_gain_slope, .residual = residual},
        };
    }

private:
    using residual_t = approximation_t::residual_t;

    // returns a residual whose fields are all finite and nonnegative, or throws residual_exception_t
    static constexpr auto admit_residual(residual_t residual, x_t left, x_t right) -> residual_t
    {
        using enum residual_error_reason_t;
        require_nonnegative_measurement(
            residual.metric_error, published_metric_error_invalid, left, right, std::nullopt);
        require_nonnegative_measurement(
            residual.weighted_error, published_weighted_error_invalid, left, right, std::nullopt);
        require_nonnegative_measurement(residual.scale, published_scale_invalid, left, right, std::nullopt);
        return residual;
    }
};

} // namespace crv::spline
