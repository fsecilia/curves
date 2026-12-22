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
#include <utility>

namespace crv::quadrature::construction {

enum class parent_audit_error_t
{
    missing_primary_samples,
    invalid_sample,
    insufficient_model_geometry,
    model_construction_failed,
    model_evaluation_failed,
    residual_exceeds_tolerance,
};

// challenges a single parent interpolant against the already evaluated child rule samples
//
// Success provides the unchanged model and its ordered observations for further gap auditing. Missing or invalid
// observations are contract failures that the caller must report. Other failures request subdivision, not a fabricated
// integral error. Neither outcome certifies the integral or its residuals.
template <std::floating_point t_scalar_t, typename t_interpolant_factory_t, typename t_noise_allowance_t>
class parent_audit_t
{
public:
    using scalar_t = t_scalar_t;
    using interpolant_factory_t = t_interpolant_factory_t;
    using noise_allowance_t = t_noise_allowance_t;
    using interpolant_t = interpolant_factory_t::interpolant_t;
    using segment_t = construction::sampled_segment_t<scalar_t>;
    using refinement_t = construction::sampled_refinement_t<scalar_t>;
    using sample_t = construction::sample_t<scalar_t>;
    using samples_t = construction::samples_t<scalar_t>;

    struct audited_model_t
    {
        interpolant_t model;
        samples_t samples;
    };

    using result_t = std::expected<audited_model_t, parent_audit_error_t>;

    constexpr parent_audit_t(interpolant_factory_t create_interpolant, noise_allowance_t allow_noise) noexcept
        : create_interpolant_{std::move(create_interpolant)}, allow_noise_{std::move(allow_noise)}
    {}

    /// builds and challenges a parent model without evaluating new quadrature rules
    ///
    /// The outer audit coordinates are one representable step inside the parent, except at the origin. This avoids
    /// sampling the other side of a partition boundary. A child observation outside this one-sided domain is not an
    /// independent challenge to the model.
    ///
    /// \pre parent and children meet the segment and refinement contracts and cover the same interval in [0, +inf)
    /// \pre mean_tolerance is finite and positive
    constexpr auto operator()(auto const& integral, segment_t const& parent, refinement_t const& refinement,
        scalar_t mean_tolerance, origin_allowance_t<scalar_t> const& origin_allowance) const -> result_t
    {
        using enum parent_audit_error_t;
        if (parent.samples.empty() || refinement.left.samples.empty() || refinement.right.samples.empty())
        {
            return std::unexpected{missing_primary_samples};
        }

        auto const first = parent.left == scalar_t{0} ? parent.left : std::nextafter(parent.left, parent.right);
        auto const last = std::nextafter(parent.right, parent.left);
        if (!(first < last)) return std::unexpected{insufficient_model_geometry};

        auto samples = samples_t{};
        samples.reserve(parent.samples.size() + 2);
        for (auto const& sample : parent.samples)
        {
            if (!valid_sample(sample, parent)) return std::unexpected{invalid_sample};
            if (first <= sample.position && sample.position <= last) samples.push_back(sample);
        }
        std::ranges::sort(samples, {}, &sample_t::position);
        samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
        for (auto i = samples.begin(); i != samples.end(); ++i)
        {
            auto const next = std::next(i);
            if (next != samples.end() && i->position == next->position) return std::unexpected{invalid_sample};
        }

        // Reuse a parent observation at an endpoint rather than evaluating it again.
        if (samples.empty() || samples.front().position != first)
        {
            auto const value = integral.evaluate_integrand(first);
            if (!std::isfinite(value)) return std::unexpected{invalid_sample};
            samples.insert(samples.begin(), {first, value});
        }
        if (samples.back().position != last)
        {
            auto const value = integral.evaluate_integrand(last);
            if (!std::isfinite(value)) return std::unexpected{invalid_sample};
            samples.push_back({last, value});
        }

        auto model = create_interpolant_(samples);
        if (!model) return std::unexpected{model_construction_failed};

        auto const tolerance = parent.tolerance * origin_allowance.tolerance_scale(parent.left, parent.right);
        auto const fraction = (parent.right - parent.left) / origin_allowance.mean_divisor(parent.left, parent.right);
        for (auto const* child : {&refinement.left, &refinement.right})
        {
            for (auto const& sample : child->samples)
            {
                if (!valid_sample(sample, *child)) return std::unexpected{invalid_sample};
                if (sample.position < first || last < sample.position) continue;

                auto const upper = std::ranges::lower_bound(samples, sample.position, {}, &sample_t::position);
                if (upper->position == sample.position)
                {
                    if (upper->value != sample.value) return std::unexpected{invalid_sample};
                    continue;
                }
                auto const lower = std::prev(upper);
                auto const width = upper->position - lower->position;
                auto const predicted = (*model)(sample.position);
                if (!predicted || !std::isfinite(*predicted)) return std::unexpected{model_evaluation_failed};

                // Compare the defect at the scale of its parent-node gap and of a possible mean-integrand query.
                // These are diagnostic scales, not bounds on the unknown area or on the interpolation error. A defect
                // that integrand noise could explain is no evidence of either.
                auto const defect = abs(sample.value - *predicted);
                auto const exceeds_tolerance = width * defect > tolerance || fraction * defect > mean_tolerance;
                if (!std::isfinite(defect) || (exceeds_tolerance && defect > allow_noise_.defect(*lower, *upper)))
                {
                    return std::unexpected{residual_exceeds_tolerance};
                }
            }
        }
        return audited_model_t{.model = std::move(*model), .samples = std::move(samples)};
    }

private:
    static constexpr auto valid_sample(sample_t const& sample, segment_t const& segment) noexcept -> bool
    {
        return std::isfinite(sample.position) && std::isfinite(sample.value) && segment.left <= sample.position
            && sample.position <= segment.right;
    }

    [[no_unique_address]] interpolant_factory_t create_interpolant_;
    [[no_unique_address]] noise_allowance_t allow_noise_;
};

} // namespace crv::quadrature::construction
