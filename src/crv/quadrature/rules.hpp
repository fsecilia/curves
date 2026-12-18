// SPDX-License-Identifier: MIT

/// \file
/// \brief quadrature rules for integrating over a range
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/rule_error.hpp>
#include <cmath>
#include <concepts>
#include <numeric>

namespace crv::quadrature::rules {

/// definite integral using 15-point Gauss-Kronrod quadrature (G7/K15)
///
/// Bounds may be signed, reversed, or equal. At zero width, the integral and its error are exactly zero and the
/// integrand is not called. The mean is the integrand at that point.
///
/// Every returned value is finite. An operation that cannot produce one throws rule_exception_t<scalar_t>. Exceptions
/// from the integrand propagate unchanged.
///
/// Only completed sums are checked. The weights are positive, so a nonfinite sample or partial sum can never become
/// finite again. A sum may still overflow when the exact integral or mean is representable. That is reported as
/// result_not_finite rather than repaired.
///
/// The interval itself is checked before any sample is taken, because finite bounds do not guarantee a finite width or
/// a nonzero half width. Every coordinate passed to the integrand is therefore finite.
///
/// Paired nodes are placed by their distance from the nearer bound, so rounding never moves a sample outside the
/// interval. It can still move one onto a bound, and several nodes of a narrow interval can share one coordinate. Once
/// that happens, the two rules no longer sample independently and their difference is not evidence of accuracy. A step
/// at a bound can then be sampled on its wrong side.
///
/// resolves() reports whether that happens for a given interval. It classifies the coordinates these operations
/// actually pass to the integrand. estimate(), integrate(), and average() keep their contracts on unresolved intervals:
/// they still sample, return, and throw exactly as they would otherwise. An embedded error estimate from an unresolved
/// interval is not standalone evidence of accuracy. One from a resolved interval is the usual uncertified Gauss-Kronrod
/// heuristic; resolved geometry is not a numerical accuracy guarantee.
template <typename t_scalar_t> struct gauss_kronrod_t
{
    using scalar_t = t_scalar_t;

    struct estimate_t
    {
        /// integral sum
        scalar_t sum;

        /// internal error estimate for value; must be non-negative
        scalar_t error;

        constexpr auto operator<=>(estimate_t const&) const noexcept -> auto = default;
        constexpr auto operator==(estimate_t const&) const noexcept -> bool = default;
    };

    // K15 has 1 center point and 7 symmetric pairs
    static constexpr auto k15_symmetric_sample_count = 7;

    // positive abscissas; G7 uses the odd indices, k15 uses them all
    //
    // These define the nodes. Evaluation places them through endpoint_distances.
    static constexpr scalar_t abscissas[k15_symmetric_sample_count] = {
        static_cast<scalar_t>(0x1.a98b2892e0c768600a87986cb9abp-3Q),
        static_cast<scalar_t>(0x1.9f95df119fd61b073a662ad1b710p-2Q),
        static_cast<scalar_t>(0x1.2c13a049dfa23d7b9520011f0c69p-1Q),
        static_cast<scalar_t>(0x1.7ba9f9be3a1d5d160239fdb75338p-1Q),
        static_cast<scalar_t>(0x1.bacf827b9bb3dc8eb243a23a7db2p-1Q),
        static_cast<scalar_t>(0x1.e5f178e7c622958378458368364dp-1Q),
        static_cast<scalar_t>(0x1.fba009d4d09b13f001a1ae4bce02p-1Q),
    };

    // distance from each abscissa to the nearer end of [-1, 1]
    //
    // Subtract before narrowing. The outermost distances are small, so subtracting rounded abscissas loses digits.
    static constexpr scalar_t endpoint_distances[k15_symmetric_sample_count] = {
        static_cast<scalar_t>(1 - 0x1.a98b2892e0c768600a87986cb9abp-3Q),
        static_cast<scalar_t>(1 - 0x1.9f95df119fd61b073a662ad1b710p-2Q),
        static_cast<scalar_t>(1 - 0x1.2c13a049dfa23d7b9520011f0c69p-1Q),
        static_cast<scalar_t>(1 - 0x1.7ba9f9be3a1d5d160239fdb75338p-1Q),
        static_cast<scalar_t>(1 - 0x1.bacf827b9bb3dc8eb243a23a7db2p-1Q),
        static_cast<scalar_t>(1 - 0x1.e5f178e7c622958378458368364dp-1Q),
        static_cast<scalar_t>(1 - 0x1.fba009d4d09b13f001a1ae4bce02p-1Q),
    };

    // weights for K15 rule
    static constexpr auto k15_center_weight = static_cast<scalar_t>(0x1.ad04f9087090f55f92f946c81e39p-3Q);
    static constexpr scalar_t k15_weights[k15_symmetric_sample_count] = {
        static_cast<scalar_t>(0x1.a2adbcbec9cd83e2b52e31473ed2p-3Q),
        static_cast<scalar_t>(0x1.85d6861c80eb0a74da6666816adcp-3Q),
        static_cast<scalar_t>(0x1.5a1f266e47d5bba3643f24a3e1dep-3Q),
        static_cast<scalar_t>(0x1.200ed0f46e8c0fdb57173cf54406p-3Q),
        static_cast<scalar_t>(0x1.ad384a34814c5b7efab57bd3e8d4p-4Q),
        static_cast<scalar_t>(0x1.026cdaa7b61c3ac5094c5937c40ap-4Q),
        static_cast<scalar_t>(0x1.77c5b67d574702bf4cbbc5a25713p-6Q),
    };

    // G7 has 1 center and 3 symmetric pairs
    static constexpr auto g7_symmetric_sample_count = 3;

    // weights for embedded G7 rule
    static constexpr scalar_t g7_center_weight = static_cast<scalar_t>(0x1.abfd7e03c2fa5b8876b34df30b13p-2Q);
    static constexpr scalar_t g7_weights[g7_symmetric_sample_count] = {
        static_cast<scalar_t>(0x1.86fe74ee32b3d64d2fa1cfb4c0c5p-2Q),
        static_cast<scalar_t>(0x1.1e6b1713d86446b4d09badbb8787p-2Q),
        static_cast<scalar_t>(0x1.092f69f826d56a7388d1b72c6454p-3Q),
    };

    /// integrates over [left, right], returns area and error estimate
    ///
    /// \throws rule_exception_t<scalar_t> if the interval cannot be scaled, or the area or error is not finite
    template <std::invocable<scalar_t> integrand_t>
    constexpr auto estimate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> estimate_t
    {
        require_finite_bounds(rule_operation_t::estimate, left, right);
        if (left == right) return {};

        auto const midpoint = std::midpoint(left, right);
        auto const half_width = nonzero_half_width(rule_operation_t::estimate, left, right);

        // evaluate center point
        auto const center_val = integrand(midpoint);
        auto k15_sum = k15_center_weight * center_val;
        auto g7_sum = g7_center_weight * center_val;

        // evaluate symmetric pairs in chunks of two
        for (auto i = 0; i < g7_symmetric_sample_count; ++i)
        {
            auto const even_idx = i * 2;
            auto const odd_idx = even_idx + 1;

            // even index (K15 only)
            auto const samples_even = symmetric_samples(left, right, half_width, even_idx);
            auto const symmetric_sum_even = integrand(samples_even.upper) + integrand(samples_even.lower);

            k15_sum += k15_weights[even_idx] * symmetric_sum_even;

            // odd index (K15 and G7)
            auto const samples_odd = symmetric_samples(left, right, half_width, odd_idx);
            auto const symmetric_sum_odd = integrand(samples_odd.upper) + integrand(samples_odd.lower);

            k15_sum += k15_weights[odd_idx] * symmetric_sum_odd;
            g7_sum += g7_weights[i] * symmetric_sum_odd;
        }

        // Handle the final even K15 pair
        static constexpr auto last_idx = k15_symmetric_sample_count - 1;

        auto const samples_last = symmetric_samples(left, right, half_width, last_idx);
        auto const sum_last = integrand(samples_last.upper) + integrand(samples_last.lower);

        k15_sum += k15_weights[last_idx] * sum_last;

        // error is the magnitude of the difference between the two rules
        using crv::abs;
        auto const error = abs((k15_sum - g7_sum) * half_width);

        auto const sum = k15_sum * half_width;

        // G7 weighs its samples more heavily than K15 does, so its sum can overflow alone
        require_finite(sum, rule_error_reason_t::result_not_finite, rule_operation_t::estimate, left, right);
        require_finite(error, rule_error_reason_t::error_not_finite, rule_operation_t::estimate, left, right);

        return estimate_t{sum, error};
    }

    /// evaluates the interval mean over [left, right]
    ///
    /// K15 integral is k15_sum * half_width. Dividing by full width cancels that scale, so the mean is simply
    /// k15_sum / 2. Computing it directly avoids forming a tiny integral first.
    ///
    /// \throws rule_exception_t<scalar_t> if a bound, the width, or the mean is not finite
    template <std::invocable<scalar_t> integrand_t>
    constexpr auto average(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
    {
        require_finite_bounds(rule_operation_t::average, left, right);
        if (left == right) return finite_mean(integrand(left), left, right);

        // the mean is not scaled by half_width, so it stays finite when half_width underflows
        //
        // Every sample then falls on the midpoint or a bound, so the result is not evidence of the interval's true
        // mean.
        auto const midpoint = std::midpoint(left, right);
        auto const half_width = finite_half_width(rule_operation_t::average, left, right);

        auto const center_val = integrand(midpoint);
        auto k15_sum = k15_center_weight * center_val;

        for (auto i = 0; i < k15_symmetric_sample_count; ++i)
        {
            auto const samples = symmetric_samples(left, right, half_width, i);
            auto const symmetric_sum = integrand(samples.upper) + integrand(samples.lower);

            k15_sum += k15_weights[i] * symmetric_sum;
        }

        return finite_mean(k15_sum / scalar_t{2}, left, right);
    }

    /// integrates over [left, right], returns area
    ///
    /// \throws rule_exception_t<scalar_t> if the interval cannot be scaled, or the area is not finite
    template <std::invocable<scalar_t> integrand_t>
    constexpr auto integrate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
    {
        require_finite_bounds(rule_operation_t::integrate, left, right);
        if (left == right) return scalar_t{0};

        auto const midpoint = std::midpoint(left, right);
        auto const half_width = nonzero_half_width(rule_operation_t::integrate, left, right);

        // evaluate center point
        auto const center_val = integrand(midpoint);
        auto k15_sum = k15_center_weight * center_val;

        // evaluate symmetric pairs
        for (auto i = 0; i < k15_symmetric_sample_count; ++i)
        {
            auto const samples = symmetric_samples(left, right, half_width, i);
            auto const symmetric_sum = integrand(samples.upper) + integrand(samples.lower);

            k15_sum += k15_weights[i] * symmetric_sum;
        }

        auto const sum = k15_sum * half_width;
        require_finite(sum, rule_error_reason_t::result_not_finite, rule_operation_t::integrate, left, right);

        return sum;
    }

    /// classifies whether the rule's sample coordinates resolve [left, right]
    ///
    /// The interval is resolved when every K15 coordinate that estimate(), integrate(), and average() pass to the
    /// integrand lies strictly inside it, and the coordinates are distinct and in design order. Design order runs from
    /// the outermost node beside left, through the midpoint, to the outermost node beside right. Reversed bounds walk
    /// from left down to right.
    ///
    /// The classification is computed from those coordinates, using the same arithmetic, rather than from a width
    /// threshold. The smallest resolved width therefore depends on where the interval lies, such as whether it
    /// straddles a power of two.
    ///
    /// The interval is unresolved when it has zero width, a nonfinite bound or width, or a half width that rounds to
    /// zero. This never samples the integrand or throws. It describes sampling geometry only, not numerical accuracy.
    constexpr auto resolves(scalar_t left, scalar_t right) const noexcept -> bool
    {
        if (!std::isfinite(left) || !std::isfinite(right) || left == right) return false;

        auto const width = right - left;
        if (!std::isfinite(width)) return false;

        auto const half_width = width / scalar_t{2};
        if (half_width == scalar_t{0}) return false;

        auto const precedes
            = [ascending = left < right](scalar_t a, scalar_t b) noexcept { return ascending ? a < b : b < a; };

        auto previous = left;
        for (auto index = int_t{k15_symmetric_sample_count - 1}; index >= 0; --index)
        {
            auto const lower = symmetric_samples(left, right, half_width, index).lower;
            if (!precedes(previous, lower)) return false;
            previous = lower;
        }

        auto const midpoint = std::midpoint(left, right);
        if (!precedes(previous, midpoint)) return false;
        previous = midpoint;

        for (auto index = int_t{0}; index < k15_symmetric_sample_count; ++index)
        {
            auto const upper = symmetric_samples(left, right, half_width, index).upper;
            if (!precedes(previous, upper)) return false;
            previous = upper;
        }

        return precedes(previous, right);
    }

    constexpr auto operator<=>(gauss_kronrod_t const&) const noexcept -> auto = default;
    constexpr auto operator==(gauss_kronrod_t const&) const noexcept -> bool = default;

private:
    /// pair of coordinates placed symmetrically about the midpoint
    struct sample_pair_t
    {
        /// coordinate measured from left
        scalar_t lower;

        /// coordinate measured from right
        scalar_t upper;
    };

    /// places one symmetric pair of nodes by its distance from each bound
    ///
    /// Every operation and resolves() take their coordinates from here, so the classification describes the same
    /// arithmetic that sampling uses. The offset is shared by both coordinates, as it always has been, so a compiler
    /// that contracts the multiply into an addition sees the same expressions everywhere.
    static constexpr auto symmetric_samples(scalar_t left, scalar_t right, scalar_t half_width, int_t index) noexcept
        -> sample_pair_t
    {
        auto const offset = endpoint_distances[index] * half_width;
        return {.lower = left + offset, .upper = right - offset};
    }

    static constexpr auto require_finite_bounds(rule_operation_t operation, scalar_t left, scalar_t right) -> void
    {
        auto const valid = std::isfinite(left) && std::isfinite(right);
        if (!valid) reject(rule_error_reason_t::bound_not_finite, operation, left, right);
    }

    static constexpr auto finite_half_width(rule_operation_t operation, scalar_t left, scalar_t right) -> scalar_t
    {
        auto const width = right - left;
        require_finite(width, rule_error_reason_t::width_not_finite, operation, left, right);
        return width / scalar_t{2};
    }

    /// halves a width that scales an integral
    ///
    /// Distinct bounds can be so close that half their difference rounds to zero. Scaling by it would report a zero
    /// integral and a zero error for any integrand.
    static constexpr auto nonzero_half_width(rule_operation_t operation, scalar_t left, scalar_t right) -> scalar_t
    {
        auto const result = finite_half_width(operation, left, right);
        if (result == scalar_t{0}) reject(rule_error_reason_t::half_width_underflow, operation, left, right);
        return result;
    }

    static constexpr auto finite_mean(scalar_t mean, scalar_t left, scalar_t right) -> scalar_t
    {
        require_finite(mean, rule_error_reason_t::result_not_finite, rule_operation_t::average, left, right);
        return mean;
    }

    static constexpr auto require_finite(
        scalar_t value, rule_error_reason_t reason, rule_operation_t operation, scalar_t left, scalar_t right) -> void
    {
        if (!std::isfinite(value)) reject(reason, operation, left, right);
    }

    [[noreturn]] static auto reject(
        rule_error_reason_t reason, rule_operation_t operation, scalar_t left, scalar_t right) -> void
    {
        throw rule_exception_t<scalar_t>{
            rule_error_t<scalar_t>{.reason = reason, .operation = operation, .left = left, .right = right}};
    }
};

} // namespace crv::quadrature::rules
