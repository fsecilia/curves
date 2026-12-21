// SPDX-License-Identifier: MIT

/// \file
/// \brief approximation quality assessment
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/spline/construction/spline_tolerance_error.hpp>
#include <algorithm>
#include <concepts>
#include <limits>

namespace crv::spline {

/// strictest tolerance that an approximation's unweighted error meets
///
/// The effective tolerance is the requested tolerance or the rounding-noise allowance, whichever is larger.
enum class approximation_quality_t
{
    meets_requested_tolerance,

    // the error exceeds the requested tolerance, but is within the rounding-noise allowance
    meets_effective_tolerance,

    exceeds_effective_tolerance,
};

/// quality of an approximation, and the effective tolerance it was judged against
template <std::floating_point scalar_t> struct approximation_assessment_t
{
    approximation_quality_t quality;
    scalar_t effective_tolerance;

    constexpr auto operator==(approximation_assessment_t const&) const noexcept -> bool = default;
};

/// assesses an approximation's residual against the requested and effective tolerances
///
/// This judges the measured error alone. It does not consider whether the interval could be subdivided to reduce it.
///
/// The requested tolerance is admitted once, at construction, so an invalid tolerance fails before any target is
/// sampled. Each call then compares an admitted residual against an effective tolerance that is valid by construction:
/// the residual's scale is finite and nonnegative at publication, relative_noise_margin is a positive fraction below
/// one, so their product is finite and nonnegative, and the larger of that and an admitted tolerance is too. The call
/// needs no checks of its own.
template <std::floating_point scalar_t> class approximation_assessor_t
{
public:
    using assessment_t = approximation_assessment_t<scalar_t>;

    // rounding-noise allowance in ulps
    //
    // Covers floating construction, fixed-segment evaluation, and residual measurement together.
    static constexpr auto ops_per_sample = int_t{16};
    static constexpr auto ulps_per_op = int_t{4};
    static constexpr auto relative_noise_margin
        = std::numeric_limits<scalar_t>::epsilon() * scalar_t{ops_per_sample * ulps_per_op};

    // a finite nonnegative scale times this margin cannot overflow or change sign
    static_assert(scalar_t{0} < relative_noise_margin && relative_noise_margin < scalar_t{1});

    /// assesses against requested_tolerance, and against the rounding-noise allowance where that is larger
    ///
    /// Zero is valid and leaves only the rounding-noise allowance.
    ///
    /// \throws spline_tolerance_exception_t<scalar_t> unless requested_tolerance is finite and nonnegative
    constexpr explicit approximation_assessor_t(scalar_t requested_tolerance)
        : requested_tolerance_{admit_spline_tolerance(requested_tolerance)}
    {}

    constexpr auto requested_tolerance() const noexcept -> scalar_t { return requested_tolerance_; }

    /// compares the unweighted error, accepting equality
    ///
    /// The effective tolerance is reported for every quality, including an error that meets the requested tolerance.
    ///
    /// \pre residual was published by interval_factory_t
    constexpr auto operator()(auto const& residual) const noexcept -> assessment_t
    {
        auto const noise_floor = residual.scale * relative_noise_margin;
        auto const effective_tolerance = std::max(requested_tolerance_, noise_floor);
        return {
            .quality = judge(residual.metric_error, effective_tolerance), .effective_tolerance = effective_tolerance};
    }

private:
    constexpr auto judge(scalar_t metric_error, scalar_t effective_tolerance) const noexcept -> approximation_quality_t
    {
        using enum approximation_quality_t;

        if (metric_error <= requested_tolerance_) return meets_requested_tolerance;
        if (metric_error <= effective_tolerance) return meets_effective_tolerance;
        return exceeds_effective_tolerance;
    }

    scalar_t requested_tolerance_;
};

} // namespace crv::spline
