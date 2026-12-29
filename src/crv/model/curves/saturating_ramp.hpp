// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/complex.hpp>
#include <crv/math/complex_traits.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/math/scalar_traits.hpp>
#include <crv/model/curve_interpretation.hpp>
#include <crv/model/curves/traits.hpp>
#include <crv/model/domain.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/reflection/param.hpp>
#include <crv/sequential_enum_name_map.hpp>
#include <cassert>
#include <cmath>
#include <complex>
#include <concepts>
#include <expected>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace crv::model::curves {

/// chooses how the ramp approaches its limit
///
/// Serialization depends on the reflected names, and the ui depends on the order. This list is append-only.
enum class saturating_ramp_profile_t
{
    arctan,
    tanh,
    exponential,
};

/// parameters of saturating_ramp_t
template <std::floating_point real_t> struct saturating_ramp_params_t
{
    real_t baseline;
    real_t limit;
    real_t slope;
    real_t sharpness;
    saturating_ramp_profile_t profile;

    constexpr auto operator==(saturating_ramp_params_t const&) const noexcept -> bool = default;
};

/// reason that saturating_ramp_params_t do not define a curve
enum class saturating_ramp_error_t : uint8_t
{
    baseline_not_finite,
    baseline_negative,
    limit_not_finite,
    limit_not_above_baseline,
    slope_not_finite,
    slope_not_positive,
    sharpness_not_finite,
    sharpness_not_positive,
    profile_invalid,
};

/// family of ramps that rise from a baseline and level off at a limit
///
///     delta = limit - baseline
///     t = slope*x/delta
///     z = t^k
///     f(x) = baseline + delta*F(z)^(1/k)
///     f'(x) = slope*F'(z)*(F(z)/z)^(1/k - 1)
///
/// f starts at baseline with exactly the authored slope, is strictly increasing and strictly concave, and approaches
/// limit asymptotically. The initial tangent line meets the limit at the knee, x = delta/slope, where t = z = 1.
///
/// k is the sharpness of the bend. As k grows, f approaches min(baseline + slope*x, limit). The derivative is smooth
/// for every finite k, so there is no critical point at the knee.
///
/// The profile chooses F, and with it how the curve approaches the limit:
///
///     arctan:      F(z) = (2/pi)*atan(pi*z/2),  algebraic tail
///     tanh:        F(z) = tanh(z),              exponential tail
///     exponential: F(z) = 1 - exp(-z),          exponential tail
///
/// The exponential profile with k = 1 is RawAccel's Natural curve without an input offset. RawAccel's decay_rate is
/// slope, its limit is limit, and its baseline is always 1.
///
/// Interpreted as sensitivity, neither sensitivity nor gain exceeds the limit. Interpreted as gain, gain stays below
/// the limit, but the resulting sensitivity, f(x) + x*f'(x), overshoots it before settling. Only arctan with k <= 1
/// avoids that.
///
/// \invariant All params are finite, baseline is nonnegative, limit is above baseline, slope and sharpness are
/// positive, and profile is one of the enumerators.
///
/// baseline temporarily duplicates common output anchoring, which is not finished: the authored graph does not show it
/// yet. Remove baseline once anchoring covers it. A baseline of 0 must stay reachable, so the ramp can start at 0.
template <is_curve_scalar t_scalar_t> class saturating_ramp_t
{
public:
    using scalar_t = t_scalar_t;
    using real_t = real_type_t<scalar_t>;
    using params_t = saturating_ramp_params_t<real_t>;
    using jet_t = crv::jet_t<scalar_t>;
    using error_t = saturating_ramp_error_t;
    using construction_result_t = std::expected<saturating_ramp_t, error_t>;

    /// constructs a curve from params that satisfy the invariant
    [[nodiscard]] static auto construct(params_t const& params) -> construction_result_t
    {
        if (!std::isfinite(params.baseline)) return std::unexpected{error_t::baseline_not_finite};
        if (params.baseline < real_t{0}) return std::unexpected{error_t::baseline_negative};
        if (!std::isfinite(params.limit)) return std::unexpected{error_t::limit_not_finite};
        if (params.limit <= params.baseline) return std::unexpected{error_t::limit_not_above_baseline};
        if (!std::isfinite(params.slope)) return std::unexpected{error_t::slope_not_finite};
        if (params.slope <= real_t{0}) return std::unexpected{error_t::slope_not_positive};
        if (!std::isfinite(params.sharpness)) return std::unexpected{error_t::sharpness_not_finite};
        if (params.sharpness <= real_t{0}) return std::unexpected{error_t::sharpness_not_positive};
        if (!is_valid(params.profile)) return std::unexpected{error_t::profile_invalid};
        return saturating_ramp_t{params};
    }

    template <typename value_t> [[nodiscard]] auto operator()(value_t input) const noexcept -> value_t
    {
        // The two sides of the knee use different forms of the same function, because z = t^k leaves the range of
        // real_t for inputs that are well inside it. At k = 16, z underflows by t = 1e-21 and overflows by
        // t = 1e20.
        //
        //     t <= 1: f - baseline = slope*x*(F(z)/z)^(1/k)
        //
        //         F(z)/z goes to 1 as z goes to 0. Raising F(z) alone to 1/k would lose the ramp when z underflows.
        //
        //     t > 1:  f - baseline = delta*F(z)^(1/k)
        //
        //         F(z) goes to 1 as z overflows. F(z)/z would go to 0 instead.
        //
        // The forms are equal everywhere, so they only differ by rounding where they meet. Branches are chosen by
        // the real part, which lets tests differentiate by complex step.

        using std::isinf;
        using std::pow;
        using std::real;

        auto const x = primal(input);
        assert(real(x) >= real_t{0} && "saturating_ramp_t: input must be nonnegative");

        auto const t = to_knee_multiple(x);
        auto const z = pow(t, k_);

        if (real(t) <= real_t{1})
        {
            // use limit definition: F(z)/z = F'(z) = 1
            if (real(z) < std::numeric_limits<real_t>::min()) { return result(input, slope_ * x, scalar_t{slope_}); }

            auto const [F, dF] = transition(z);
            auto const ratio = F / z;
            auto const secant = slope_ * pow(ratio, r_);
            return result(input, secant * x, secant * dF / ratio);
        }

        // use limit definition: F(z) = 1, z*F'(z) = 0
        if (isinf(real(z))) return value_t{scalar_t{limit_}};

        auto const [F, dF] = transition(z);
        auto const rise = delta_ * pow(F, r_);
        return result(input, rise, rise * (z * dF / F) / x);
    }

    /// evaluates from log(x); a jet carries log(x) and d(log x)
    ///
    /// This has the same branches as linear evaluation, with slope*x written as delta*t. Only t has to be
    /// representable, not x.
    template <typename value_t> [[nodiscard]] auto evaluate_log(value_t log_x) const noexcept -> value_t
    {
        using std::exp;
        using std::isinf;
        using std::pow;
        using std::real;

        auto const log_t = primal(log_x) + log_rate_;
        auto const z = exp(k_ * log_t);

        if (real(log_t) <= real_t{0})
        {
            auto const tangent_line = delta_ * exp(log_t);

            // use limit definition: F(z)/z = F'(z) = 1
            if (real(z) < std::numeric_limits<real_t>::min()) return result(log_x, tangent_line, tangent_line);

            auto const [F, dF] = transition(z);
            auto const ratio = F / z;
            auto const rise = tangent_line * pow(ratio, r_);
            return result(log_x, rise, rise * dF / ratio);
        }

        // use limit definition: F(z) = 1, z*F'(z) = 0
        if (isinf(real(z))) return value_t{scalar_t{limit_}};

        auto const [F, dF] = transition(z);
        auto const rise = delta_ * pow(F, r_);
        return result(log_x, rise, rise * (z * dF / F));
    }

    /// finite nonnegative input coordinate
    [[nodiscard]] constexpr auto input_domain() const noexcept -> model::input_domain_t<real_t>
    {
        return {real_t{0}, std::numeric_limits<real_t>::max()};
    }

    /// no interior critical points
    ///
    /// The knee is analytic for every finite sharpness. Publishing it only constrains the spline to a knot that the
    /// curve does not need, which costs accuracy at high sharpness.
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }

private:
    explicit saturating_ramp_t(params_t const& params) noexcept
        : baseline_{params.baseline}, limit_{params.limit}, delta_{params.limit - params.baseline},
          slope_{params.slope}, rate_{split(params.slope) / split(delta_)}, k_{params.sharpness},
          r_{real_t{1} / params.sharpness}, log_rate_{std::log(params.slope) - std::log(delta_)},
          profile_{params.profile}
    {}

    /// value split into a significand and a power of 2, whose quotient cannot overflow or underflow
    struct scaled_t
    {
        real_t significand;
        int exponent;

        /// divides the parts separately
        friend auto operator/(scaled_t num, scaled_t den) noexcept -> scaled_t
        {
            return {num.significand / den.significand, num.exponent - den.exponent};
        }
    };

    static auto split(real_t value) noexcept -> scaled_t
    {
        auto exponent = 0;
        auto const significand = std::frexp(value, &exponent);
        return {significand, exponent};
    }

    /// calculates t = slope*x/delta
    ///
    /// t can be representable even when slope/delta is not. If delta is small enough, the quotient overflows, and
    /// multiplying it by x = 0 would give NaN rather than 0. Combine the significands instead, and add the exponents.
    /// Only the final ldexp can overflow or underflow, and it does so only when t does. Wherever the quotient is a
    /// normal number and so is t, this rounds exactly as x*(slope/delta) does.
    [[nodiscard]] auto to_knee_multiple(scalar_t x) const noexcept -> scalar_t
    {
        auto const scale = [this](real_t part) {
            auto const [significand, exponent] = split(part);
            return std::ldexp(significand * rate_.significand, exponent + rate_.exponent);
        };
        if constexpr (is_complex<scalar_t>) return {scale(x.real()), scale(x.imag())};
        else return scale(x);
    }

    /// admits only named enumerators, which transition() relies on
    static constexpr auto is_valid(saturating_ramp_profile_t profile) noexcept -> bool
    {
        switch (profile)
        {
            case saturating_ramp_profile_t::arctan:
            case saturating_ramp_profile_t::tanh:
            case saturating_ramp_profile_t::exponential: return true;
        }
        return false;
    }

    /// F(z) and F'(z)
    struct transition_t
    {
        scalar_t value;
        scalar_t derivative;
    };

    /// evaluates the normalized profile
    ///
    /// Every profile has F(0) = 0, F'(0) = 1, and F(inf) = 1.
    [[nodiscard]] auto transition(scalar_t z) const noexcept -> transition_t
    {
        using std::atan;
        using std::exp;
        using std::tanh;

        static constexpr auto one = real_t{1};

        switch (profile_)
        {
            case saturating_ramp_profile_t::arctan:
            {
                static constexpr auto half_pi = std::numbers::pi_v<real_t> / real_t{2};
                auto const u = half_pi * z;
                return {atan(u) / half_pi, one / (one + u * u)};
            }

            case saturating_ramp_profile_t::tanh:
            {
                // sech^2(z) = 4e^-2z/(1 + e^-2z)^2; 1 - tanh^2(z) would cancel in the tail
                auto const e_m2z = exp(real_t{-2} * z);
                auto const denominator = one + e_m2z;
                return {tanh(z), real_t{4} * e_m2z / (denominator * denominator)};
            }

            case saturating_ramp_profile_t::exponential: return {-complex_step_expm1(-z), exp(-z)};
        }
        std::unreachable();
    }

    /// applies the baseline, and the chain rule for jets
    template <typename value_t>
    [[nodiscard]] auto result(value_t input, scalar_t rise, scalar_t derivative) const noexcept -> value_t
    {
        if constexpr (is_jet<value_t>) return {baseline_ + rise, derivative * tangent(input)};
        else return baseline_ + rise;
    }

    real_t baseline_;
    real_t limit_;
    real_t delta_; // limit - baseline
    real_t slope_;
    scaled_t rate_; // dt/dx = slope/delta
    real_t k_; // sharpness
    real_t r_; // 1/sharpness
    real_t log_rate_; // log(slope/delta), formed without the quotient, which can overflow
    saturating_ramp_profile_t profile_;
};

/// authored parameters of saturating_ramp_t
///
/// The sharpness range is a design choice, not a numerical limit. Below 1/8, the curve bends so early that it
/// stays far below its limit at every useful speed. At 16, the knee is already within 3% of a hard corner, and
/// a steep ramp much sharper than that is narrower than the runtime spline can resolve.
struct saturating_ramp_config_t
{
    /// curve that this config authors, evaluated with scalar_t
    template <typename scalar_t> using curve_t = saturating_ramp_t<scalar_t>;

    static constexpr auto default_interpretation = curve_interpretation_t::sensitivity;

    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> baseline{"baseline", 1.0};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 0.0, 1e3>> limit{"limit", 1.5};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1e-3, 1e3>> slope{"slope", 0.1};
    reflection::param_t<float_t, reflection::constraints::static_t<float_t, 1.0 / 8, 16.0>> sharpness{"sharpness", 1.0};
    reflection::param_t<saturating_ramp_profile_t> profile{"profile", saturating_ramp_profile_t::exponential};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        self.baseline.reflect(inspector);
        self.limit.reflect(inspector);
        self.slope.reflect(inspector);
        self.sharpness.reflect(inspector);
        self.profile.reflect(inspector);

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(saturating_ramp_config_t const&) const noexcept -> bool = default;
};

/// converts from frontend config to implementation params
///
/// Saturating ramp exposes its mathematical parameters directly, so this is a passthrough.
template <std::floating_point real_t>
constexpr auto to_params(saturating_ramp_config_t const& config) -> saturating_ramp_params_t<real_t>
{
    return {
        .baseline = static_cast<real_t>(config.baseline.value()),
        .limit = static_cast<real_t>(config.limit.value()),
        .slope = static_cast<real_t>(config.slope.value()),
        .sharpness = static_cast<real_t>(config.sharpness.value()),
        .profile = config.profile.value(),
    };
}

} // namespace crv::model::curves

namespace crv::reflection {

/// exposes saturating ramp profiles through generic config reflection
template <> struct enum_t<model::curves::saturating_ramp_profile_t>
{
    static constexpr auto map
        = sequential_enum_name_map<model::curves::saturating_ramp_profile_t>("arctan", "tanh", "exponential");
};

} // namespace crv::reflection
