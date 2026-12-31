// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sample_message.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>
#include <limits>

namespace crv::qt {
namespace {

struct graph_sample_message_test_t : Test
{
    using scalar_t = target_scalar_t;
    using failure_t = ui::graph_sample_failure_t<scalar_t>;
    using rejection_t = ui::graph_rejection_t<scalar_t>;
    using sampling_error_t = pipeline::configuration::trace_sampling_error_t<scalar_t>;
    using evaluation_error_t = pipeline::configuration::target_evaluation_error_t<scalar_t>;
    using coordinate_error_t = target::trace_coordinate_error_t<scalar_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    template <typename detail_t> static auto evaluation_failure(detail_t const& detail) -> failure_t
    {
        return {sampling_error_t{.detail = evaluation_error_t{.detail = detail}}};
    }

    static auto curve_failure() -> failure_t
    {
        return evaluation_failure(
            shaping::curve_evaluation_diagnostic_t<scalar_t>{.reason = shaping::curve_evaluation_error_t::nan,
                .operation = shaping::curve_evaluation_operation_t::evaluation,
                .coordinate = 2.5});
    }

    static auto target_failure() -> failure_t
    {
        return evaluation_failure(
            target::curve_target_error_t<scalar_t>{.reason = target::curve_target_error_reason_t::tangent_not_finite,
                .operation = target::curve_target_operation_t::transfer_jet,
                .coordinate = 2.5});
    }
};

struct graph_sample_message_case_t
{
    char const* name;
    graph_sample_message_test_t::failure_t failure;
    curve_input_t curve_input;
    char const* message;
};

struct graph_sample_message_case_test_t : graph_sample_message_test_t, WithParamInterface<graph_sample_message_case_t>
{};

TEST_P(graph_sample_message_case_test_t, describes_failure)
{
    EXPECT_EQ(graph_sample_failure_message(GetParam().failure, GetParam().curve_input),
        QString::fromUtf8(GetParam().message));
}

using fixture_t = graph_sample_message_test_t;
graph_sample_message_case_t const graph_sample_message_cases[] = {
    // found by the graph
    {"invalid_range", {fixture_t::rejection_t{.reason = ui::graph_sample_error_t::invalid_range}},
        curve_input_t::sampled, "Graph sampling range is not representable."},
    {"nonfinite_gain", {fixture_t::rejection_t{.reason = ui::graph_sample_error_t::nonfinite_gain, .coordinate = 2.5}},
        curve_input_t::sampled, "Curve returned a nonfinite gain.\nSample input: 2.5"},
    {"nonfinite_sensitivity",
        {fixture_t::rejection_t{
            .reason = ui::graph_sample_error_t::nonfinite_differential_sensitivity, .coordinate = 2.5}},
        curve_input_t::sampled, "Curve returned a nonfinite differential sensitivity.\nSample input: 2.5"},

    // coordinate rejected by the target
    {"coordinate_not_finite",
        {fixture_t::sampling_error_t{
            .detail = fixture_t::coordinate_error_t{.reason = target::trace_coordinate_error_reason_t::not_finite,
                .coordinate = std::numeric_limits<float_t>::infinity(),
                .domain_end = 256}}},
        curve_input_t::sampled, "Sample input inf is not finite."},
    {"coordinate_outside_domain",
        {fixture_t::sampling_error_t{
            .detail = fixture_t::coordinate_error_t{.reason = target::trace_coordinate_error_reason_t::outside_domain,
                .coordinate = 300,
                .domain_end = 256}}},
        curve_input_t::sampled, "Sample input 300 is outside the curve's domain, which is 0 to 256."},

    // evaluation; only the input of an integrated curve can be a quadrature node
    {"sampled_curve", fixture_t::curve_failure(), curve_input_t::sampled,
        "The curve could not be sampled.\nCurve evaluation failed at input 2.5: Not a number."},
    {"integrated_curve", fixture_t::curve_failure(), curve_input_t::sampled_or_integrated,
        "The curve could not be sampled.\nCurve evaluation failed at input 2.5: Not a number.\n"
        "This input may come from integrating the curve, not from the graph."},
    {"integrated_target", fixture_t::target_failure(), curve_input_t::sampled_or_integrated,
        "The curve could not be sampled.\n"
        "Could not build the acceleration curve: the transfer derivative at input 2.5 is not finite."},
};
INSTANTIATE_TEST_SUITE_P(failures, graph_sample_message_case_test_t, ValuesIn(graph_sample_message_cases),
    test_name_generator_t<graph_sample_message_case_t>{});

} // namespace
} // namespace crv::qt
