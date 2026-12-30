// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "quality_report_message.hpp"
#include <crv/i18n.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/spline/construction/spline/amr/refinement_report.hpp>
#include <string>
#include <utility>

namespace crv::qt {
namespace {

using quality_report_t = pipeline::configuration::compiler_t::quality_report_t;
using spline_report_t = quality_report_t::spline_report_t;
using scalar_t = quality_report_t::scalar_t;
using x_t = spline_report_t::x_t;

// lists only the reasons that apply, each with its number of segments
auto limiting_reasons(spline::interval_outcome_counts_t const& counts) -> std::string
{
    auto result = std::string{};
    auto const append = [&](std::string const& reason) {
        if (!result.empty()) result += ", ";
        result += reason;
    };

    if (counts.segment_budget_exhausted)
    {
        append(CRV_TR("segment budget exhausted: {}", counts.segment_budget_exhausted));
    }
    if (counts.children_below_min_width)
    {
        append(CRV_TR("minimum segment width reached: {}", counts.children_below_min_width));
    }
    if (counts.no_interior_midpoint) append(CRV_TR("segment cannot be divided: {}", counts.no_interior_midpoint));
    return result;
}

// names one velocity when neighboring fixed endpoints round to the same scalar
auto affected_range(x_t fixed_left, x_t fixed_right) -> std::string
{
    auto const left = from_fixed<scalar_t>(fixed_left);
    auto const right = from_fixed<scalar_t>(fixed_right);
    if (left == right) return CRV_TR("Affected velocities: near {}.", left);
    return CRV_TR("Affected velocities: within {} to {}.", left, right);
}

// The report has no range that encloses the segments within the allowance, so this locates only the largest error.
auto error_location(spline_report_t::interval_error_t const& error) -> std::string
{
    auto const left = from_fixed<scalar_t>(error.left);
    auto const right = from_fixed<scalar_t>(error.right);
    if (left == right) return CRV_TR("Its segment is near velocity {}.", left);
    return CRV_TR("Its segment covers velocities {} to {}.", left, right);
}

auto effective_tolerance_message(spline_report_t const& report) -> std::string
{
    // Without an excess, the largest error belongs to a segment that needed the allowance, because every other
    // segment's error is within the smaller requested tolerance.
    auto const& worst = report.max_error.value();
    auto const& counts = report.counts;

    auto result = CRV_TR("Part of the applied curve meets its tolerance only after allowing for rounding noise.");
    result += '\n';
    result += CRV_TR("Affected segments: {} of {}.", counts.meets_effective_tolerance, counts.total());
    result += '\n';
    result += CRV_TR("Largest sampled gain error: {:.6g} (requested tolerance {:.6g}, {:.6g} with the allowance).",
        worst.metric_error, report.requested_tolerance, worst.effective_tolerance);
    result += '\n';
    result += error_location(worst);
    return result;
}

auto excess_message(spline_report_t const& report) -> std::string
{
    auto const& excess = report.excess.value();
    auto const& counts = report.counts;
    auto const affected_count = counts.above_effective_tolerance();

    auto result = CRV_TR("Warning: part of the applied curve exceeds its approximation tolerance.");
    result += '\n';
    result += CRV_TR("Affected segments: {} of {} ({}).", affected_count, counts.total(), limiting_reasons(counts));
    result += '\n';
    result += affected_range(excess.left, excess.right);
    if (affected_count > 1)
    {
        result += ' ';
        result += CRV_TR("Other segments in this range may meet the tolerance.");
    }
    result += '\n';
    result += CRV_TR("Largest sampled gain error in an affected segment: {:.6g} (tolerance {:.6g}).",
        excess.worst.metric_error, excess.worst.effective_tolerance);
    return result;
}

// describes how well the spline fits the gain, if there is anything to say about it
auto spline_message(spline_report_t const& report) -> std::optional<status_message_t>
{
    if (report.excess)
    {
        return status_message_t{
            .text = QString::fromStdString(excess_message(report)), .severity = status_severity_t::warning};
    }
    if (report.counts.meets_effective_tolerance)
    {
        return status_message_t{
            .text = QString::fromStdString(effective_tolerance_message(report)), .severity = status_severity_t::info};
    }
    return std::nullopt;
}

// describes an integration that may have missed the tolerance before the spline was fitted
auto integration_message(quality_report_t::integration_error_t const& error, scalar_t tolerance) -> QString
{
    auto result = CRV_TR("Warning: the sensitivity curve could not be integrated accurately enough.");
    result += '\n';
    result += CRV_TR("Largest estimated gain error: {:.6g}, near velocity {} (tolerance {:.6g}).", error.error,
        error.coordinate, tolerance);
    return QString::fromStdString(result);
}

} // namespace

auto quality_report_message(quality_report_t const& report) -> std::optional<status_message_t>
{
    auto const integration_excess = report.integration_excess();
    if (!integration_excess) return spline_message(report.spline);

    auto text = integration_message(*integration_excess, report.spline.requested_tolerance);
    if (auto const spline = spline_message(report.spline)) text += "\n\n" + spline->text;
    return status_message_t{.text = std::move(text), .severity = status_severity_t::warning};
}

} // namespace crv::qt
