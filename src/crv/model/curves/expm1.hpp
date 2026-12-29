// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/domain.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <expected>
#include <limits>
#include <vector>

namespace crv::model::curves {

/// parameters of expm1_t
template <std::floating_point real_t> struct expm1_params_t
{
    real_t speed_scale;

    constexpr auto operator==(expm1_params_t const&) const noexcept -> bool = default;
};

/// reason that expm1_params_t do not define a curve
enum class expm1_error_t : uint8_t
{
    speed_scale_not_finite,
    speed_scale_not_positive,
};

/// exponential curve through the origin
///
///     f(x) = expm1(x/p) = exp(x/p) - 1
///     f'(x) = exp(x/p)/p = (f(x) + 1)/p
///
/// p is the speed scale. The slope at the origin is 1/p, and f(x) + 1 grows by a factor of e every p.
///
/// The output is unbounded, but the curve has no finite pole. Every nonnegative finite input is in the domain, even
/// though the output overflows once x/p exceeds the log of the largest finite scalar. For p < 1, the slope overflows
/// before the value does.
///
/// Rounding x/p limits accuracy at large outputs. A relative error of e in the quotient becomes a relative error of
/// about e*x/p in exp(x/p).
///
/// \invariant p is finite and positive.
template <std::floating_point t_scalar_t> class expm1_t
{
public:
    using scalar_t = t_scalar_t;
    using params_t = expm1_params_t<scalar_t>;
    using jet_t = crv::jet_t<scalar_t>;
    using error_t = expm1_error_t;
    using construction_result_t = std::expected<expm1_t, error_t>;

    /// constructs a curve from params that satisfy the invariant
    [[nodiscard]] static auto construct(params_t const& params) -> construction_result_t
    {
        if (!std::isfinite(params.speed_scale)) return std::unexpected{error_t::speed_scale_not_finite};
        if (params.speed_scale <= scalar_t{0}) return std::unexpected{error_t::speed_scale_not_positive};
        return expm1_t{params};
    }

    [[nodiscard]] auto operator()(scalar_t input) const noexcept -> scalar_t
    {
        assert(input >= scalar_t{0} && "expm1_t: input must be nonnegative");
        return std::expm1(input / p_);
    }

    [[nodiscard]] auto operator()(jet_t input) const noexcept -> jet_t
    {
        auto const y = operator()(primal(input));
        return {y, scale_tangent(tangent(input), y)};
    }

    /// evaluates from log(x); a jet carries log(x) and d(log x)
    ///
    /// Only x/p has to be representable, not x.
    [[nodiscard]] auto evaluate_log(scalar_t log_x) const noexcept -> scalar_t
    {
        return std::expm1(std::exp(log_x - log_p_));
    }

    [[nodiscard]] auto evaluate_log(jet_t log_x) const noexcept -> jet_t
    {
        // df/d(log x) = exp(t)*t, with t = x/p
        auto const t = std::exp(primal(log_x) - log_p_);
        auto const y = std::expm1(t);
        return {y, (y + scalar_t{1}) * (t * tangent(log_x))};
    }

    /// finite nonnegative input coordinate
    [[nodiscard]] constexpr auto input_domain() const noexcept -> model::input_domain_t<scalar_t>
    {
        return {scalar_t{0}, std::numeric_limits<scalar_t>::max()};
    }

    /// no interior critical points
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

private:
    explicit expm1_t(params_t const& params) noexcept : p_{params.speed_scale}, log_p_{std::log(params.speed_scale)} {}

    /// multiplies the input tangent by the slope, (y + 1)/p
    ///
    /// The product can be representable even when the slope, or any other partial product, is not. Split each
    /// factor into a significand in [1/2, 1) and a power of 2. The significands combine to a magnitude in (1/4, 2),
    /// and the exponents add far inside the range of int. Only the final ldexp can overflow or underflow, and it
    /// does so only when the result does. A zero tangent has a zero significand, so it stays exactly zero.
    [[nodiscard]] auto scale_tangent(scalar_t dx, scalar_t y) const noexcept -> scalar_t
    {
        auto const growth = y + scalar_t{1};

        // frexp does not specify an exponent for infinity; the jet has no usable tangent here either way
        if (!std::isfinite(growth)) return dx * growth;

        auto dx_exponent = 0;
        auto growth_exponent = 0;
        auto p_exponent = 0;
        auto const dx_significand = std::frexp(dx, &dx_exponent);
        auto const growth_significand = std::frexp(growth, &growth_exponent);
        auto const p_significand = std::frexp(p_, &p_exponent);

        return std::ldexp(
            growth_significand / p_significand * dx_significand, growth_exponent - p_exponent + dx_exponent);
    }

    scalar_t p_;
    scalar_t log_p_;
};

} // namespace crv::model::curves
