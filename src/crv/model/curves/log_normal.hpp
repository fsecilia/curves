// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/complex.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/lambert.hpp>
#include <crv/math/scalar_traits.hpp>
#include <crv/model/curve_interpretation.hpp>
#include <crv/model/curves/authored_parameter.hpp>
#include <crv/model/curves/traits.hpp>
#include <crv/model/domain.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/param.hpp>
#include <cmath>
#include <complex>
#include <expected>
#include <numbers>
#include <optional>
#include <variant>
#include <vector>

namespace crv::model::curves {

/// parameters of log_normal_t
template <std::floating_point real_t> struct log_normal_params_t
{
    real_t baseline;
    real_t limit;
    real_t mu;
    real_t sigma;
};

/// reason that log_normal_params_t do not define a curve
enum class log_normal_error_t : uint8_t
{
    baseline_not_finite,
    baseline_negative,
    limit_not_finite,
    limit_not_above_baseline,
    mu_not_finite,
    sigma_not_finite,
    sigma_not_positive,
    transition_rate_not_finite, // 1/(sigma*sqrt2) overflows
    transition_rate_not_positive, // 1/(sigma*sqrt2) underflows
};

/// finds the first reason that the endpoints do not define a curve
///
/// The curve depends on these conditions, and so does the authored conversion, which divides by the rise.
template <std::floating_point real_t>
constexpr auto find_log_normal_endpoint_error(real_t baseline, real_t limit) -> std::optional<log_normal_error_t>
{
    if (!std::isfinite(baseline)) return log_normal_error_t::baseline_not_finite;
    if (baseline < real_t{0}) return log_normal_error_t::baseline_negative;
    if (!std::isfinite(limit)) return log_normal_error_t::limit_not_finite;
    if (limit <= baseline) return log_normal_error_t::limit_not_above_baseline;
    return std::nullopt;
}

/// log-normal curve
///
/// This curve is the CDF of a log-normal:
///
///     f(x) = 1/2 + 1/2 erf((log x - mu)/(sigma*sqrt2))
///
/// f rises monotonically from a saturated floor of 0 and approaches a limit of 1.0 asymptotically. The curve then
/// applies an affine transform to offset the baseline and scale the limit. The final curve output is:
///
///     delta = limit - baseline
///     z = (log(x) - mu)/(sigma*sqrt2)
///     f(x)  = baseline + delta*(1/2 + 1/2*erf(z)),
///     f'(x) = delta*exp(-z^2)/(x*sigma*sqrt(2*pi))
///
/// \invariant All params are finite, baseline is nonnegative, limit is above baseline, and sigma is positive. The rate
/// dz/d(log x) derived from sigma is finite and positive.
template <typename t_scalar_t> class log_normal_t
{
public:
    using scalar_t = t_scalar_t;
    using real_t = real_type_t<scalar_t>;
    using params_t = log_normal_params_t<real_t>;

    using jet_t = crv::jet_t<scalar_t>;

    using error_t = log_normal_error_t;
    using construction_result_t = std::expected<log_normal_t, error_t>;

    static constexpr auto x_origin_saturation_threshold = real_t{1e-12};

    /// constructs a curve from params that satisfy the invariant
    [[nodiscard]] static constexpr auto construct(params_t const& params) -> construction_result_t
    {
        if (auto const error = find_log_normal_endpoint_error(params.baseline, params.limit))
        {
            return std::unexpected{*error};
        }
        if (!std::isfinite(params.mu)) return std::unexpected{error_t::mu_not_finite};
        if (!std::isfinite(params.sigma)) return std::unexpected{error_t::sigma_not_finite};
        if (params.sigma <= real_t{0}) return std::unexpected{error_t::sigma_not_positive};

        auto const result = log_normal_t{params};
        if (!std::isfinite(std::real(result.dz_ds))) return std::unexpected{error_t::transition_rate_not_finite};
        if (std::real(result.dz_ds) <= real_t{0}) return std::unexpected{error_t::transition_rate_not_positive};
        return result;
    }

    constexpr explicit log_normal_t(params_t const& params) noexcept
        : baseline_{params.baseline}, scale_{params.limit - params.baseline}, mu_{params.mu},
          dz_ds{scalar_t{1} / (params.sigma * sqrt2_)}
    {}

    template <typename value_t> constexpr auto operator()(value_t input) const noexcept -> value_t
    {
        using std::log;
        using std::real;

        auto const x = primal(input);

        // origin branch
        if (real(x) < x_origin_saturation_threshold) return value_t{baseline_};

        auto const z = calc_z(log(x));
        if constexpr (is_jet<value_t>)
        {
            auto const inv_x = scalar_t{1} / x;
            auto const d1 = calc_log_slope(z) * inv_x;
            return {calc_value(z), d1 * tangent(input)};
        }
        else return value_t{calc_value(z)};
    }

    /// evaluates from log(x); a jet carries log(x) and d(log x)
    template <typename value_t> [[nodiscard]] constexpr auto evaluate_log(value_t log_x) const noexcept -> value_t
    {
        auto const z = calc_z(primal(log_x));
        if constexpr (is_jet<value_t>) return {calc_value(z), calc_log_slope(z) * tangent(log_x)};
        else return calc_value(z);
    }

    /// every finite real input coordinate is admissible
    [[nodiscard]] constexpr auto input_domain() const noexcept -> model::input_domain_t<real_t>
    {
        return model::input_domain_t<real_t>::full();
    }

    /// no interior critical points
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

private:
    // linear in log(x)
    constexpr auto calc_z(scalar_t s) const noexcept -> scalar_t { return (s - mu_) * dz_ds; }

    constexpr auto calc_value(scalar_t z) const noexcept -> scalar_t
    {
        auto const f = scalar_t{0.5} + scalar_t{0.5} * complex_step_erf(z);
        return scale_ * f + baseline_;
    }

    /// df/d(log x)
    constexpr auto calc_log_slope(scalar_t z) const noexcept -> scalar_t
    {
        using std::exp;
        return scale_ * dz_ds * rsqrt_pi_ * exp(-(z * z));
    }

    static constexpr auto sqrt2_ = std::numbers::sqrt2_v<real_t>;
    static constexpr auto rsqrt_pi_ = std::numbers::inv_sqrtpi_v<real_t>;

    scalar_t baseline_;
    scalar_t scale_;
    scalar_t mu_; // log(center) + width
    scalar_t dz_ds; // dz/ds = 1/(sigma*sqrt2), sigma = sqrt(width)
};

/// authored parameters of log_normal_t
struct log_normal_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = log_normal_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::sensitivity;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> baseline{"baseline", 2.0 / 3.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> limit{"limit", 1.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> accel_peak{"accel_peak", 5.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> max_accel{"max_accel", 0.2};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.baseline.reflect(inspector);
        self.limit.reflect(inspector);
        self.accel_peak.reflect(inspector);
        self.max_accel.reflect(inspector);

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(log_normal_config_t const&) const noexcept -> bool = default;
};

/// reason that a log_normal_config_t cannot be converted
using log_normal_conversion_error_t = std::variant<authored_parameter_error_t, log_normal_error_t>;

/// converts from frontend config to implementation params
///
/// This function solves (mu, sigma) from (acceleration_peak, maximum_acceleration):
///
///     argmax f' = exp(mu - sigma^2) => mu = log(acceleration_peak) + sigma^2
///     f'(acceleration_peak) = delta*exp(-sigma^2/2)/(acceleration_peak*sigma*sqrt(2*pi)) = maximum_acceleration
///
/// With u = log(x), f' maximizes -(u - mu)^2/(2*sigma^2) - u, giving u* = mu - sigma^2.
///
/// The solution exists only for a positive rise, acceleration_peak, and maximum_acceleration, so those are checked
/// first. The authored ranges include 0 for both accelerations. The solution itself can still be out of range, which
/// the curve checks.
template <std::floating_point real_t>
constexpr auto to_params(log_normal_config_t const& config)
    -> std::expected<log_normal_params_t<real_t>, log_normal_conversion_error_t>
{
    using std::numbers::pi_v;

    auto const acceleration_peak = config.accel_peak.value();
    auto const maximum_acceleration = config.max_accel.value();
    auto const baseline = config.baseline.value();
    auto const limit = config.limit.value();

    if (auto const error = find_log_normal_endpoint_error(baseline, limit))
    {
        return std::unexpected{log_normal_conversion_error_t{*error}};
    }
    if (!(acceleration_peak > 0))
    {
        return std::unexpected{log_normal_conversion_error_t{authored_parameter_error_t{config.accel_peak.name()}}};
    }
    if (!(maximum_acceleration > 0))
    {
        return std::unexpected{log_normal_conversion_error_t{authored_parameter_error_t{config.max_accel.name()}}};
    }

    real_t const scale = limit - baseline;
    real_t const normalized_slope
        = (maximum_acceleration * acceleration_peak * std::sqrt(real_t{2} * pi_v<real_t>)) / scale;
    real_t const lambert_input = real_t{1} / (normalized_slope * normalized_slope);

    real_t const normal_variance = lambert_w0(lambert_input);

    return log_normal_params_t<real_t>{
        .baseline = baseline,
        .limit = limit,
        .mu = std::log(acceleration_peak) + normal_variance,
        .sigma = std::sqrt(normal_variance),
    };
}

} // namespace crv::model::curves
