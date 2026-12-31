// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sample_message.hpp"
#include <crv/i18n.hpp>
#include <crv/overloaded.hpp>
#include <string>
#include <utility>
#include <variant>

namespace crv::qt {
namespace {

using scalar_t = target_scalar_t;
using rejection_t = ui::graph_rejection_t<scalar_t>;
using sampling_error_t = pipeline::configuration::trace_sampling_error_t<scalar_t>;
using evaluation_error_t = pipeline::configuration::target_evaluation_error_t<scalar_t>;
using coordinate_error_t = target::trace_coordinate_error_t<scalar_t>;
using curve_error_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

auto reason_message(ui::graph_sample_error_t reason) -> std::string
{
    using enum ui::graph_sample_error_t;
    switch (reason)
    {
        case invalid_range: return CRV_TR_C("GraphWidget", "Graph sampling range is not representable.");
        case nonfinite_gain: return CRV_TR_C("GraphWidget", "Curve returned a nonfinite gain.");
        case nonfinite_differential_sensitivity:
            return CRV_TR_C("GraphWidget", "Curve returned a nonfinite differential sensitivity.");
    }
    std::unreachable();
}

auto rejection_message(rejection_t const& error) -> std::string
{
    auto message = reason_message(error.reason);
    if (error.coordinate) message = CRV_TR_C("GraphWidget", "{}\nSample input: {}", message, *error.coordinate);
    return message;
}

auto coordinate_message(coordinate_error_t const& error) -> std::string
{
    using enum target::trace_coordinate_error_reason_t;
    switch (error.reason)
    {
        case not_finite: return CRV_TR_C("GraphWidget", "Sample input {} is not finite.", error.coordinate);
        case outside_domain:
            return CRV_TR_C("GraphWidget", "Sample input {} is outside the curve's domain, which is 0 to {}.",
                error.coordinate, error.domain_end);
    }
    std::unreachable();
}

auto evaluation_message(evaluation_error_t const& error, curve_input_t curve_input) -> std::string
{
    auto const detail
        = std::visit([](auto const& detail) { return target_diagnostic_message(detail).toStdString(); }, error.detail);
    auto message = CRV_TR_C("GraphWidget", "The curve could not be sampled.\n{}", detail);

    // every other diagnostic says what its coordinate is
    if (curve_input == curve_input_t::sampled_or_integrated && std::holds_alternative<curve_error_t>(error.detail))
    {
        message = CRV_TR_C(
            "GraphWidget", "{}\nThis input may come from integrating the curve, not from the graph.", message);
    }
    return message;
}

} // namespace

auto graph_sample_failure_message(ui::graph_sample_failure_t<scalar_t> const& failure, curve_input_t curve_input)
    -> QString
{
    auto const message = std::visit(
        overloaded_t{
            [](rejection_t const& error) { return rejection_message(error); },
            [&](sampling_error_t const& error) {
                return std::visit(
                    overloaded_t{
                        [](coordinate_error_t const& detail) { return coordinate_message(detail); },
                        [&](evaluation_error_t const& detail) { return evaluation_message(detail, curve_input); },
                    },
                    error.detail);
            },
        },
        failure.reason);
    return QString::fromStdString(message);
}

} // namespace crv::qt
