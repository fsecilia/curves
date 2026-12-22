// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/math/abs.hpp>
#include <crv/quadrature/construction/origin_allowance.hpp>
#include <crv/quadrature/construction/segment.hpp>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <expected>
#include <iterator>
#include <numeric>
#include <utility>

namespace crv::quadrature::construction {

enum class gap_audit_error_t
{
    invalid_sample,
    no_interior_midpoint,
    uncertainty_not_representable,
    model_evaluation_failed,
    residual_exceeds_tolerance,
};

// challenges the fixed parent model between observed rule samples
//
// Invalid observations are contract failures that the caller must report. Other failures request subdivision,
// without changing the rule's integral error estimate. Passing this finite audit is not an accuracy certificate.
template <std::floating_point t_scalar_t, typename t_noise_allowance_t> class gap_audit_t
{
public:
    using scalar_t = t_scalar_t;
    using noise_allowance_t = t_noise_allowance_t;
    using sample_t = construction::sample_t<scalar_t>;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using result_t = std::expected<void, gap_audit_error_t>;

    constexpr explicit gap_audit_t(noise_allowance_t allow_noise) noexcept : allow_noise_{std::move(allow_noise)} {}

    /// checks each initially significant gap, then its more uncertain half if warranted
    ///
    /// Consumes the successful parent audit by value so the caller can move its observations here. Child rule
    /// samples augment those observations, but never change the parent model. The shared child boundary is included
    /// exactly, with one-sided observations at the outer bounds supplied by the parent audit.
    ///
    /// The origin allowance is that of the parent, which both children inherit until they are assessed in turn.
    ///
    /// \pre audited is the successful parent audit for these inputs
    /// \pre the integrand is monotone on the parent interval (between its one-sided bounds)
    /// \pre mean_tolerance is finite and positive
    constexpr auto operator()(auto const& integral, segment_t const& parent, refinement_t const& refinement,
        auto audited, scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> result_t
    {
        using enum gap_audit_error_t;
        auto& points = audited.samples;
        auto const first = points.front().position;
        auto const last = points.back().position;
        auto const midpoint = refinement.left.right;
        if (midpoint < first || last < midpoint) return std::unexpected{no_interior_midpoint};

        // Merge actual observations, excluding samples on the other side of an outer boundary.
        points.reserve(points.size() + refinement.left.samples.size() + refinement.right.samples.size() + 1);
        for (auto const* child : {&refinement.left, &refinement.right})
        {
            for (auto const& point : child->samples)
            {
                if (first <= point.position && point.position <= last) points.push_back(point);
            }
        }
        std::ranges::sort(points, {}, &sample_t::position);
        points.erase(std::unique(points.begin(), points.end()), points.end());
        for (auto it = points.begin(); it != points.end(); ++it)
        {
            auto const next = std::next(it);
            if (next != points.end() && it->position == next->position) return std::unexpected{invalid_sample};
        }

        // The production rule already samples this midpoint. Other rules may require an extra observation.
        auto const middle = std::ranges::lower_bound(points, midpoint, {}, &sample_t::position);
        if (middle->position != midpoint)
        {
            auto const value = integral.evaluate_integrand(midpoint);
            if (!std::isfinite(value)) return std::unexpected{invalid_sample};
            points.insert(middle, {midpoint, value});
        }

        auto const tolerance_scale = origin_allowance.tolerance_scale(parent.left, parent.right);
        auto const parent_fraction
            = (parent.right - parent.left) / origin_allowance.mean_divisor(parent.left, parent.right);
        for (auto it = points.begin(); std::next(it) != points.end(); ++it)
        {
            auto const gap = gap_t{*it, *std::next(it)};
            auto const& child = gap.right.position <= midpoint ? refinement.left : refinement.right;
            auto const allowance = allowance_t{
                .integral = child.tolerance * tolerance_scale,
                .mean = mean_tolerance,
                .parent_fraction = parent_fraction,
                .gap_fraction = gap.width() / origin_allowance.mean_divisor(parent.left, gap.right.position),
            };
            auto const result = audit_gap(integral, audited.model, gap, allowance);
            if (!result) return result;
        }
        return {};
    }

private:
    struct gap_t
    {
        sample_t left;
        sample_t right;

        constexpr auto width() const noexcept -> scalar_t { return right.position - left.position; }
        constexpr auto variation() const noexcept -> scalar_t { return abs(right.value - left.value); }
    };

    struct allowance_t
    {
        scalar_t integral;
        scalar_t mean;
        scalar_t parent_fraction;
        scalar_t gap_fraction;
    };

    // Tests the original defect budget without forming potentially tiny products of a tolerance and a width.
    // In exact arithmetic, defect must not exceed min(integral / width, mean / gap_fraction, mean / parent_fraction).
    static constexpr auto exceeds_allowance(gap_t const& gap, scalar_t defect, allowance_t const& allowance) noexcept
        -> bool
    {
        return gap.width() * defect > allowance.integral || allowance.gap_fraction * defect > allowance.mean
            || allowance.parent_fraction * defect > allowance.mean;
    }

    // Samples the bracket midpoint, challenging the original model on the original gap's defect scale.
    constexpr auto probe(auto const& integral, auto const& model, gap_t const& bracket, gap_t const& original,
        allowance_t const& allowance) const -> std::expected<sample_t, gap_audit_error_t>
    {
        using enum gap_audit_error_t;
        auto const position = std::midpoint(bracket.left.position, bracket.right.position);
        if (!(bracket.left.position < position && position < bracket.right.position))
        {
            return std::unexpected{no_interior_midpoint};
        }
        auto const value = integral.evaluate_integrand(position);
        if (!std::isfinite(value)) return std::unexpected{invalid_sample};

        auto const predicted = model(position);
        if (!predicted || !std::isfinite(*predicted)) return std::unexpected{model_evaluation_failed};

        // Integrand noise on the original gap could explain a defect this small, whatever the tolerances.
        auto const defect = abs(value - *predicted);
        if (!std::isfinite(defect)
            || (exceeds_allowance(original, defect, allowance)
                && defect > allow_noise_.defect(original.left, original.right)))
        {
            return std::unexpected{residual_exceeds_tolerance};
        }
        return sample_t{position, value};
    }

    constexpr auto audit_gap(
        auto const& integral, auto const& model, gap_t const& gap, allowance_t const& allowance) const -> result_t
    {
        using enum gap_audit_error_t;
        auto const variation = gap.variation();
        if (!std::isfinite(variation)) return std::unexpected{uncertainty_not_representable};

        // Monotone observations enclose the unknown gap area within an uncertainty of width * variation.
        // The residual rule may assign weight over a wider interval, so also screen on the parent-scale mean.
        if (!(gap.width() * variation > allowance.integral || allowance.parent_fraction * variation > allowance.mean))
        {
            return {};
        }

        auto const middle = probe(integral, model, gap, gap, allowance);
        if (!middle) return std::unexpected{middle.error()};

        auto const left = gap_t{gap.left, *middle};
        auto const right = gap_t{*middle, gap.right};
        auto const left_variation = left.variation();
        auto const right_variation = right.variation();
        if (!std::isfinite(left_variation) || !std::isfinite(right_variation))
        {
            return std::unexpected{uncertainty_not_representable};
        }

        // Divide both area uncertainties by the same original width. This preserves their ordering in exact
        // arithmetic while avoiding area overflow or underflow when selecting and screening the second bracket.
        auto const left_uncertainty = (left.width() / gap.width()) * left_variation;
        auto const right_uncertainty = (right.width() / gap.width()) * right_variation;
        auto const choose_left = left_uncertainty >= right_uncertainty;
        auto const uncertainty = choose_left ? left_uncertainty : right_uncertainty;
        if (!exceeds_allowance(gap, uncertainty, allowance)) return {};

        auto const second = probe(integral, model, choose_left ? left : right, gap, allowance);
        if (!second) return std::unexpected{second.error()};
        return {};
    }

    [[no_unique_address]] noise_allowance_t allow_noise_;
};

} // namespace crv::quadrature::construction
