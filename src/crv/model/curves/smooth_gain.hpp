// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/scalar_traits.hpp>
#include <crv/model/curve_interpretation.hpp>
#include <crv/model/domain.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <expected>
#include <limits>
#include <utility>
#include <vector>

namespace crv::model::curves {

/// parameters of smooth_gain_t
template <std::floating_point real_t> struct smooth_gain_params_t
{
    real_t g_t;
    real_t g_f;
    real_t v_50;
    real_t elasticity;

    constexpr auto operator==(smooth_gain_params_t const&) const noexcept -> bool = default;
};

/// reason that smooth_gain_params_t do not define a curve
enum class smooth_gain_error_t : uint8_t
{
    g_t_not_finite,
    g_t_not_positive,
    g_f_not_finite,
    g_f_not_above_g_t,
    v_50_not_finite,
    v_50_not_positive,
    elasticity_not_finite,
    elasticity_not_positive,
    hill_exponent_not_finite, // elasticity is too large, or log(g_f/g_t) rounds to 0
    hill_exponent_not_positive, // elasticity is too small
};

/// two-zone gain with a log-logistic transition in log gain
///
///     L = log(g_f/g_t)
///     k = 4*elasticity/L
///     z = v/v_50
///     H(v) = z^k/(1 + z^k)
///     g(v) = exp(log(g_t) + L*H(v))
///
/// The curve starts exactly at g_t, reaches the geometric midpoint sqrt(g_t*g_f) at v_50, and approaches g_f
/// asymptotically. `elasticity` is the peak gain elasticity:
///
///     E(v) = v*g'(v)/g(v) = 4*elasticity*H(v)*(1 - H(v))
///     E(v_50) = elasticity
///
/// \invariant All params are finite, with 0 < g_t < g_f, v_50 > 0, and elasticity > 0. The Hill exponent k derived from
/// them is finite and positive.
///
/// k may be 1 or less. The gain is still continuous at the origin, but its slope there is not zero, and for k < 1 it is
/// infinite. Evaluation reports a zero slope at exactly 0 for every k.
///
/// That zero is a finite stand-in, not the derivative. Compiled curves do not depend on it. They fit the transfer
/// T(v) = v*g(v), whose slope at the origin is g(0) for every k, and take that from its limit rather than from here.
///
/// This curve started as a smooth transition between a tracking regime and flick regime. The original version
/// interpolated between the logarithms of the regime gains using a normalized transition function H:
///
///     g(v) = g_t*(g_f/g_t)^H(v)
///
/// The first implementations used finite-support C1, C2, C3, and C-infinity transitions. In practice, these appeared to
/// concentrate the change in gain too sharply. Experiments with asymmetric polynomial transitions improved the
/// distribution of elasticity. Tinkering eventually led to asymptotic transitions based on cumulative distribution
/// functions.
///
/// We explored the log-normal CDF before adopting the Hill equation (Naka-Rushton function) for its similar behavior,
/// simpler evaluation, and more tractable elasticity.
///
/// Then we noticed a distinct similarity between the formulation with a Hill transition and RawAccel's Synchronous
/// curve at smooth = 0.5. It turns out, they're literally identical. With no input offset, that curve is recovered by
/// choosing:
///
///     g_t = 1 / motivity
///     g_f = motivity
///     v_50 = sync_speed
///     elasticity = 2 * gamma / log(motivity)
///
/// What a result! SmoothGain generalizes this particular form of Synchronous by allowing independent endpoint gains.
/// This was a wild coincidence, not a goal.
template <std::floating_point t_scalar_t> class smooth_gain_t
{
public:
    using scalar_t = t_scalar_t;
    using params_t = smooth_gain_params_t<scalar_t>;
    using jet_t = crv::jet_t<scalar_t>;
    using error_t = smooth_gain_error_t;
    using construction_result_t = std::expected<smooth_gain_t, error_t>;

    /// constructs a curve from params that satisfy the invariant
    [[nodiscard]] static auto construct(params_t const& params) -> construction_result_t
    {
        if (!std::isfinite(params.g_t)) return std::unexpected{error_t::g_t_not_finite};
        if (params.g_t <= scalar_t{0}) return std::unexpected{error_t::g_t_not_positive};
        if (!std::isfinite(params.g_f)) return std::unexpected{error_t::g_f_not_finite};
        if (params.g_f <= params.g_t) return std::unexpected{error_t::g_f_not_above_g_t};
        if (!std::isfinite(params.v_50)) return std::unexpected{error_t::v_50_not_finite};
        if (params.v_50 <= scalar_t{0}) return std::unexpected{error_t::v_50_not_positive};
        if (!std::isfinite(params.elasticity)) return std::unexpected{error_t::elasticity_not_finite};
        if (params.elasticity <= scalar_t{0}) return std::unexpected{error_t::elasticity_not_positive};

        auto const result = smooth_gain_t{params};
        if (!std::isfinite(result.k_)) return std::unexpected{error_t::hill_exponent_not_finite};
        if (result.k_ <= scalar_t{0}) return std::unexpected{error_t::hill_exponent_not_positive};
        return result;
    }

    template <typename value_t> [[nodiscard]] auto operator()(value_t input) const noexcept -> value_t
    {
        using std::exp;

        auto const x = primal(input);
        assert(x >= scalar_t{0} && "smooth_gain_t: input must be nonnegative");

        if (x == scalar_t{0}) return value_t{g_t_};

        auto const transition = transition_value(std::log(x));
        auto const gain = exp(log_g_t_ + log_gain_delta_ * transition);

        if constexpr (is_jet<value_t>)
        {
            auto const gain_elasticity = scalar_t{4} * elasticity_ * transition * (scalar_t{1} - transition);
            return {gain, gain * gain_elasticity / x * tangent(input)};
        }
        else return value_t{gain};
    }

    /// evaluates from log(x); a jet carries log(x) and d(log x)
    template <typename value_t> [[nodiscard]] auto evaluate_log(value_t log_x) const noexcept -> value_t
    {
        auto const transition = transition_value(primal(log_x));
        auto const gain = std::exp(log_g_t_ + log_gain_delta_ * transition);
        if constexpr (is_jet<value_t>)
        {
            auto const gain_elasticity = scalar_t{4} * elasticity_ * transition * (scalar_t{1} - transition);
            return {gain, gain * gain_elasticity * tangent(log_x)};
        }
        else return gain;
    }

    /// finite nonnegative input coordinate
    [[nodiscard]] constexpr auto input_domain() const noexcept -> model::input_domain_t<scalar_t>
    {
        return {scalar_t{0}, std::numeric_limits<scalar_t>::max()};
    }

    /// no interior critical points
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

private:
    explicit smooth_gain_t(params_t const& params) noexcept
        : g_t_{params.g_t}, v_50_{params.v_50}, elasticity_{params.elasticity}
    {
        using std::log;

        log_g_t_ = log(g_t_);
        log_gain_delta_ = log(params.g_f) - log_g_t_;
        log_v_50_ = log(v_50_);
        k_ = scalar_t{4} * elasticity_ / log_gain_delta_;
    }

    /// evaluates the Hill/Naka-Rushton transition without forming z^k
    [[nodiscard]] auto transition_value(scalar_t log_input) const noexcept -> scalar_t
    {
        using std::exp;

        auto const logit = k_ * (log_input - log_v_50_);
        if (logit >= scalar_t{0})
        {
            auto const exp_negative = exp(-logit);
            return scalar_t{1} / (scalar_t{1} + exp_negative);
        }

        auto const exp_positive = exp(logit);
        return exp_positive / (scalar_t{1} + exp_positive);
    }

    scalar_t g_t_;
    scalar_t v_50_;
    scalar_t elasticity_;
    scalar_t log_g_t_{};
    scalar_t log_gain_delta_{};
    scalar_t log_v_50_{};
    scalar_t k_{};
};

/// authored parameters of smooth_gain_t
struct smooth_gain_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = smooth_gain_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::gain;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> g_t{"g_t", 2.0 / 3.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> g_f{"g_f", 3.0 / 2.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> v_50{"v_50", 5.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> elasticity{"elasticity", 1.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.g_t.reflect(inspector);
        self.g_f.reflect(inspector);
        self.v_50.reflect(inspector);
        self.elasticity.reflect(inspector);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(smooth_gain_config_t const&) const noexcept -> bool = default;
};

/// converts from frontend config to implementation params
///
/// Smooth gain exposes its mathematical parameters directly, so this is a passthrough.
template <std::floating_point real_t>
constexpr auto to_params(smooth_gain_config_t const& config) -> smooth_gain_params_t<real_t>
{
    return {
        .g_t = static_cast<real_t>(config.g_t.value()),
        .g_f = static_cast<real_t>(config.g_f.value()),
        .v_50 = static_cast<real_t>(config.v_50.value()),
        .elasticity = static_cast<real_t>(config.elasticity.value()),
    };
}

} // namespace crv::model::curves
