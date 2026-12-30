// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/concepts.hpp>
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <cassert>
#include <cmath>
#include <utility>
#include <vector>

namespace crv::shaping {

/// throws unless shaped output is usable for spline construction
///
/// Shaping is plain arithmetic. A nonfinite value survives a finite scale and translation, so checking once here
/// catches overflow from any earlier step. The check belongs outside every output transform, because an upper limiter
/// can still turn an overflowing curve into a finite plateau.
///
/// Positioning a curve at zero can leave its flat floor slightly below zero, because the floor and the origin round
/// differently. Output down to -negative_tolerance is therefore returned unchanged. The caller picks a tolerance that
/// is harmless to its consumer.
template <typename t_nested_curve_t>
    requires curves::is_curve<t_nested_curve_t, typename t_nested_curve_t::scalar_t>
class output_validated_curve_t
{
public:
    using nested_curve_t = t_nested_curve_t;
    using scalar_t = nested_curve_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;
    using exception_t = curve_evaluation_exception_t<scalar_t>;

    constexpr output_validated_curve_t(nested_curve_t curve, scalar_t negative_tolerance) noexcept
        : curve_{std::move(curve)}, negative_tolerance_{negative_tolerance}
    {
        assert(std::isfinite(negative_tolerance_) && negative_tolerance_ >= scalar_t{0}
            && "output_validated_curve_t: tolerance must be finite and nonnegative");
    }

    /// evaluates finite output, or throws exception_t
    [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t
    {
        auto const output = curve_(input);
        validate_primal(output, input);
        return output;
    }

    /// evaluates finite output and derivative, or throws exception_t
    ///
    /// An invalid primal is reported in preference to an invalid tangent.
    [[nodiscard]] auto operator()(jet_t input) const -> jet_t
    {
        auto const output = curve_(input);
        validate_primal(primal(output), primal(input));
        if (!std::isfinite(tangent(output))) reject(curve_evaluation_error_t::nonfinite_derivative, primal(input));
        return output;
    }

    /// validation leaves the nested input domain unchanged
    [[nodiscard]] auto input_domain() const -> curves::input_domain_t<scalar_t> { return curve_.input_domain(); }

    /// validation leaves x-space critical points unchanged
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return curve_.critical_points(); }

private:
    auto validate_primal(scalar_t output, scalar_t input) const -> void
    {
        using enum curve_evaluation_error_t;
        if (std::isnan(output)) reject(nan, input);
        if (std::isinf(output)) reject(output < scalar_t{0} ? negative_infinity : positive_infinite_primal, input);
        if (output < -negative_tolerance_) reject(negative_finite_result, input);
    }

    [[noreturn]] static auto reject(curve_evaluation_error_t reason, scalar_t input) -> void
    {
        throw exception_t{diagnostic_t{
            .reason = reason,
            .operation = curve_evaluation_operation_t::output_validation,
            .coordinate = input,
        }};
    }

    nested_curve_t curve_;
    scalar_t negative_tolerance_;
};

} // namespace crv::shaping
