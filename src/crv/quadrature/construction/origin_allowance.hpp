// SPDX-License-Identifier: MIT

/// \file
/// \brief tolerance shares and limits near the origin for a known first query
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <algorithm>
#include <concepts>
#include <limits>
#include <optional>

namespace crv::quadrature::construction {

/// stops refinement toward the origin once it can no longer matter to a query
///
/// The tolerance of an interval is proportional to its width, which keeps the estimated error of the mean over [0, x]
/// within the mean tolerance for every x, however small. A curve that approaches the origin slowly, such as a small
/// power of x, cannot meet that on the interval touching 0 at any width. If the smallest positive query is known, only
/// means from there on matter, so the interval touching 0 can keep a fixed share instead.
///
/// With mean tolerance e, first query q, and interval [a, b], the area allowance becomes:
///
///     a == 0        e * max(b, q / 2)
///     0 < a < q     e * (b - a) / 2
///     otherwise     e * (b - a), the ordinary share
///
/// The second row pays for the first: at every interval boundary x >= q, the allowances still sum to at most e * x. The
/// allowances apply to error estimates, so this does not bound the true error. Nothing is claimed about means before q.
/// Without a first query, every interval keeps its ordinary share and limits.
template <std::floating_point t_scalar_t> struct origin_allowance_t
{
    using scalar_t = t_scalar_t;

    /// depth limit of the interval touching 0 when the first query is known
    ///
    /// Only one interval touches 0 at each depth, so this chain cannot branch, and its fixed share makes it end. If
    /// samples of a monotone integrand span V over the interval, its error estimates are at most about 2.9 * V per unit
    /// width: the parent model can amplify half the span by 1 plus its Lebesgue constant, 4.7 for the default rule.
    /// Each halving then approaches a share that no longer shrinks. From 256, with e = 1e-10 and q = 2^-52, 128 levels
    /// suffice for V up to 5e9.
    static constexpr auto depth_limit = int_t{128};

    /// smallest positive coordinate that will be queried, if known; finite, positive, and inside the domain
    std::optional<scalar_t> first_query{};

    /// factor to apply to an interval's width-proportional tolerance
    constexpr auto tolerance_scale(scalar_t left, scalar_t right) const noexcept -> scalar_t
    {
        if (!first_query) return 1;
        if (left == scalar_t{0})
        {
            // a tiny interval can overflow the ratio, and an infinite tolerance would accept anything
            return std::clamp(*first_query / 2 / right, scalar_t{1}, std::numeric_limits<scalar_t>::max());
        }
        return left < *first_query ? scalar_t{0.5} : scalar_t{1};
    }

    /// divisor that converts an area error in an interval starting at left to the scale of a mean
    ///
    /// This is ordinarily right, where a mean first includes the whole interval.
    constexpr auto mean_divisor(scalar_t left, scalar_t right) const noexcept -> scalar_t
    {
        if (!first_query) return right;
        if (left == scalar_t{0}) return std::max(right, *first_query / 2);
        return left < *first_query ? right / 2 : right;
    }

    /// true if an interval starting at left uses depth_limit and has no minimum width
    ///
    /// A minimum width guards against intervals too narrow to resolve distinct samples, but next to 0 coordinates stay
    /// resolvable at any width that matters. Unresolved child geometry still stops refinement there.
    constexpr auto extends_limits(scalar_t left) const noexcept -> bool { return first_query && left == scalar_t{0}; }

    constexpr auto operator==(origin_allowance_t const&) const noexcept -> bool = default;
};

} // namespace crv::quadrature::construction
