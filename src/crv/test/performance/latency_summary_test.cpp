// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "latency_summary.hpp"
#include <crv/test/test.hpp>

namespace crv::performance {
namespace {

using namespace std::chrono_literals;

struct latency_summary_test_case_t
{
    char const* name;
    std::vector<duration_t> samples;
    latency_summary_t expected;
};

struct latency_summary_test_t : TestWithParam<latency_summary_test_case_t>
{};

TEST_P(latency_summary_test_t, summarizes)
{
    EXPECT_EQ(summarize_latency(GetParam().samples), GetParam().expected);
}

latency_summary_test_case_t const latency_summary_test_cases[] = {
    {"one", {7ns}, {.sample_count = 1, .median = 7ns, .max = 7ns}},
    {"pair_takes_midpoint", {10ns, 20ns}, {.sample_count = 2, .median = 15ns, .max = 20ns}},
    {"midpoint_rounds_toward_zero", {10ns, 13ns}, {.sample_count = 2, .median = 11ns, .max = 13ns}},
    {"odd_unsorted", {30ns, 10ns, 20ns}, {.sample_count = 3, .median = 20ns, .max = 30ns}},
    {"even_unsorted", {40ns, 10ns, 30ns, 20ns}, {.sample_count = 4, .median = 25ns, .max = 40ns}},
    {"outlier_moves_only_max", {1ns, 2ns, 3ns, 4ns, 1000ns}, {.sample_count = 5, .median = 3ns, .max = 1000ns}},
};
INSTANTIATE_TEST_SUITE_P(cases, latency_summary_test_t, ValuesIn(latency_summary_test_cases),
    test_name_generator_t<latency_summary_test_case_t>{});

} // namespace
} // namespace crv::performance
