// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/domain.hpp>
#include <crv/diagnostic_exception.hpp>
#include <crv/math/jet/jet.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace crv::shaping {

/// classifies invalid curve evaluation inputs and results
enum class curve_evaluation_error_t : uint8_t
{
    negative_finite_result,
    negative_infinity,
    nan,
    unexpected_positive_infinity, // overflow in limiter arithmetic, not in the curve
    positive_infinite_primal, // overflow where a finite value is required
    nonfinite_derivative,
    nonfinite_input_tangent,
    input_outside_domain, // includes nonfinite input
};

/// identifies the operation that rejected an authored evaluation
enum class curve_evaluation_operation_t : uint8_t
{
    evaluation, // authored curve itself
    limiter, // limiter transition arithmetic
    output_validation, // final check of the shaped output
};

/// describes a hard authored evaluation failure
///
/// The coordinate travels with the failure because quadrature and residual nodes are unknown to the code that handles
/// it.
template <std::floating_point t_scalar_t> struct curve_evaluation_diagnostic_t
{
    using scalar_t = t_scalar_t;

    curve_evaluation_error_t reason;
    curve_evaluation_operation_t operation;
    scalar_t coordinate; // input presented to the operation

    constexpr auto operator==(curve_evaluation_diagnostic_t const&) const noexcept -> bool = default;
};

/// reports a hard authored evaluation failure to hosted consumers
///
/// Handlers match on the exact scalar type, so throw and catch the precision used by the evaluated curve.
template <std::floating_point scalar_t>
using curve_evaluation_exception_t = diagnostic_exception_t<curve_evaluation_diagnostic_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(curve_evaluation_error_t reason) -> std::string_view
{
    using enum curve_evaluation_error_t;
    switch (reason)
    {
        case negative_finite_result: return "negative_finite_result";
        case negative_infinity: return "negative_infinity";
        case nan: return "nan";
        case unexpected_positive_infinity: return "unexpected_positive_infinity";
        case positive_infinite_primal: return "positive_infinite_primal";
        case nonfinite_derivative: return "nonfinite_derivative";
        case nonfinite_input_tangent: return "nonfinite_input_tangent";
        case input_outside_domain: return "input_outside_domain";
    }
    std::unreachable();
}

/// names the operation in untranslated diagnostics
constexpr auto operation_name(curve_evaluation_operation_t operation) -> std::string_view
{
    using enum curve_evaluation_operation_t;
    switch (operation)
    {
        case evaluation: return "evaluation";
        case limiter: return "limiter";
        case output_validation: return "output_validation";
    }
    std::unreachable();
}

/// supplies what() for curve_evaluation_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(curve_evaluation_diagnostic_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("curve {} failed: {} at input {}", operation_name(diagnostic.operation),
        error_name(diagnostic.reason), diagnostic.coordinate);
}

/// evaluates an authored curve and reports invalid input or output by throwing exception_t
///
/// Checks run in a fixed order: input domain, input tangent, output primal, output tangent. The first two run before
/// the curve is evaluated. The reason describes the value that was rejected, not the arithmetic that caused it.
/// Exceptions from the curve itself propagate unchanged.
template <typename t_evaluator_t>
    requires std::floating_point<typename t_evaluator_t::scalar_t>
class curve_evaluator_t
{
public:
    using evaluator_t = t_evaluator_t;
    using scalar_t = evaluator_t::scalar_t;
    using jet_t = crv::jet_t<scalar_t>;
    using diagnostic_t = curve_evaluation_diagnostic_t<scalar_t>;
    using exception_t = curve_evaluation_exception_t<scalar_t>;

    constexpr explicit curve_evaluator_t(evaluator_t evaluator) noexcept : evaluator_{std::move(evaluator)} {}

    /// evaluates a nonnegative scalar
    ///
    /// Positive infinity is a valid result. It means the computed output overflowed, which an upper limiter can still
    /// turn into a finite plateau. A caller that needs a finite value must check for it.
    [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t
    {
        validate_domain(input);
        auto const output = evaluator_(input);
        validate_nonnegative(output, input);
        return output;
    }

    /// evaluates a finite nonnegative primal and a finite tangent
    ///
    /// An overflowed primal is rejected here, because it has no usable derivative.
    [[nodiscard]] auto operator()(jet_t input) const -> jet_t
    {
        using enum curve_evaluation_error_t;

        auto const coordinate = primal(input);
        validate_domain(coordinate);
        if (!std::isfinite(tangent(input))) reject(nonfinite_input_tangent, coordinate);

        auto const output = evaluator_(input);
        validate_nonnegative(primal(output), coordinate);
        if (!std::isfinite(primal(output))) reject(positive_infinite_primal, coordinate);
        if (!std::isfinite(tangent(output))) reject(nonfinite_derivative, coordinate);
        return output;
    }

    /// forwards the evaluator input domain
    [[nodiscard]] constexpr auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
    {
        return evaluator_.input_domain();
    }

    /// forwards evaluator critical points
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return evaluator_.critical_points(); }

private:
    auto validate_domain(scalar_t input) const -> void
    {
        if (!input_domain().contains(input)) reject(curve_evaluation_error_t::input_outside_domain, input);
    }

    static auto validate_nonnegative(scalar_t output, scalar_t input) -> void
    {
        using enum curve_evaluation_error_t;
        if (std::isnan(output)) reject(nan, input);
        if (output < scalar_t{0}) reject(std::isinf(output) ? negative_infinity : negative_finite_result, input);
    }

    [[noreturn]] static auto reject(curve_evaluation_error_t reason, scalar_t input) -> void
    {
        throw exception_t{diagnostic_t{
            .reason = reason,
            .operation = curve_evaluation_operation_t::evaluation,
            .coordinate = input,
        }};
    }

    evaluator_t evaluator_;
};

} // namespace crv::shaping
