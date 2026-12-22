// SPDX-License-Identifier: MIT

/// \file
/// \brief diagnostics for adaptive refinement that cannot produce a valid result
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/diagnostic_exception.hpp>
#include <concepts>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace crv::quadrature {

/// classifies adaptive refinement that has no usable result
///
/// The first group rejects what a rule returned. The default rule checks its own results and throws
/// rule_exception_t instead, so only a substituted rule can cause these.
///
/// The second group rejects arithmetic on valid rule results. Finite operands can still overflow. As with rule errors,
/// this does not prove that the exact integral is nonfinite.
///
/// The next group reports an interval that cannot be assessed. The partition is still valid, the arithmetic finite, and
/// the rule's own result may even be accurate; neither reason claims that the exact integral is unrepresentable.
/// no_interior_midpoint means nothing representable lies between the bounds to split at. It takes precedence.
/// unresolved_parent_geometry means the rule's own samples of the interval coincide or touch its bounds, so its
/// estimate cannot serve as an independent baseline for judging a refinement. See gauss_kronrod_t::resolves().
/// Audit observation failures report missing rule samples, nonfinite or out-of-bounds samples, or conflicting values
/// at the same coordinate; these are different from a valid diagnostic requesting refinement.
///
/// assessment_budget_exhausted means construction was still requesting work after its last permitted assessment. The
/// bounds are those of the next interval, which was not assessed. This is a defensive stop: an interval that merely
/// cannot reach its tolerance is reported through the receipt instead.
enum class adaptive_error_reason_t : uint8_t
{
    coarse_area_not_finite,
    child_area_not_finite,
    child_error_not_finite,
    child_error_negative,

    area_sum_not_finite,
    error_sum_not_finite,
    area_difference_not_finite, // between the children's summed area and the parent's coarse area

    no_interior_midpoint,
    unresolved_parent_geometry,

    audit_samples_missing,
    audit_sample_invalid,

    assessment_budget_exhausted,
};

/// describes a refinement step that has no valid result
///
/// The bounds are those of the rejected rule result, those of the parent when combining its children, or those of the
/// interval that cannot be, or was not, assessed. The integrand sample responsible, if there is one, is not known.
///
/// An interval that was assessed but could not reach its tolerance is not an error; it sets refinement_limited in the
/// receipt.
template <std::floating_point scalar_t> struct adaptive_error_t
{
    adaptive_error_reason_t reason;
    scalar_t left;
    scalar_t right;

    constexpr auto operator==(adaptive_error_t const&) const noexcept -> bool = default;
};

/// reports a failed refinement step to hosted consumers
///
/// Handlers match on the exact scalar type.
template <std::floating_point scalar_t> using adaptive_exception_t = diagnostic_exception_t<adaptive_error_t<scalar_t>>;

/// names the reason in untranslated diagnostics
constexpr auto error_name(adaptive_error_reason_t reason) -> std::string_view
{
    using enum adaptive_error_reason_t;
    switch (reason)
    {
        case coarse_area_not_finite: return "coarse_area_not_finite";
        case child_area_not_finite: return "child_area_not_finite";
        case child_error_not_finite: return "child_error_not_finite";
        case child_error_negative: return "child_error_negative";
        case area_sum_not_finite: return "area_sum_not_finite";
        case error_sum_not_finite: return "error_sum_not_finite";
        case area_difference_not_finite: return "area_difference_not_finite";
        case no_interior_midpoint: return "no_interior_midpoint";
        case unresolved_parent_geometry: return "unresolved_parent_geometry";
        case audit_samples_missing: return "audit_samples_missing";
        case audit_sample_invalid: return "audit_sample_invalid";
        case assessment_budget_exhausted: return "assessment_budget_exhausted";
    }
    std::unreachable();
}

/// supplies what() for adaptive_exception_t
template <std::floating_point scalar_t>
auto diagnostic_message(adaptive_error_t<scalar_t> const& diagnostic) -> std::string
{
    return std::format("adaptive quadrature failed: {} over [{}, {}]", error_name(diagnostic.reason), diagnostic.left,
        diagnostic.right);
}

} // namespace crv::quadrature
