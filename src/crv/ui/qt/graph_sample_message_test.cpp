// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "graph_sample_message.hpp"
#include <crv/i18n.hpp>
#include <crv/test/test.hpp>

namespace crv::qt {
namespace {

struct graph_sample_message_case_t
{
    ui::graph_sample_error_t reason;
    char const* message;
};

graph_sample_message_case_t const graph_sample_message_cases[] = {
    {ui::graph_sample_error_t::invalid_range, "Graph sampling range is not representable."},
    {ui::graph_sample_error_t::nonfinite_primal, "Curve returned a nonfinite value."},
    {ui::graph_sample_error_t::nonfinite_tangent, "Curve returned a nonfinite derivative."},
};

struct graph_sample_message_test_t : TestWithParam<graph_sample_message_case_t>
{
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(graph_sample_message_test_t, describes_reason)
{
    EXPECT_EQ(graph_sample_reason_message(GetParam().reason), GetParam().message);
}

INSTANTIATE_TEST_SUITE_P(reasons, graph_sample_message_test_t, ValuesIn(graph_sample_message_cases));

} // namespace
} // namespace crv::qt
