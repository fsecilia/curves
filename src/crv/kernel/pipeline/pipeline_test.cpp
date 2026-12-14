// SPDX-License-Identifier: GPL-2.0+ OR MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "pipeline.h"
#include <crv/kernel/input/abi.h>
#include <crv/pipeline.hpp>
#include <crv/test/test.hpp>
#include <cstddef>
#include <tuple>
#include <vector>

namespace crv {
namespace {

TEST(kernel_pipeline_test, reports_required_tail_storage_size)
{
    EXPECT_EQ(sizeof(pipeline_t) + alignof(pipeline_t) - 1, crv_pipeline_storage_size());
}

TEST(kernel_pipeline_test, constructs_processes_and_destroys_in_c_owned_storage)
{
    auto const storage_size = static_cast<std::size_t>(crv_pipeline_storage_size());
    auto storage = std::vector<std::byte>(storage_size + 1);
    auto* unaligned_storage = static_cast<void*>(storage.data());

    if (reinterpret_cast<uint_t>(unaligned_storage) % alignof(pipeline_t) == 0) unaligned_storage = storage.data() + 1;

    auto* const pipeline = crv_pipeline_construct(unaligned_storage);
    EXPECT_EQ(0U, reinterpret_cast<uint_t>(pipeline) % alignof(pipeline_t));

    auto values = crv_input_value_t{};
    auto const result = crv_pipeline_process(pipeline, &values, 2, 1, 1, 1);

    EXPECT_EQ(CRV_PIPELINE_RESULT_INVALID_REPORT, result.status);
    EXPECT_EQ(2U, result.count);

    crv_pipeline_destroy(pipeline);
}

TEST(kernel_pipeline_test, exposes_inactive_status_through_c_bridge)
{
    auto const storage_size = static_cast<std::size_t>(crv_pipeline_storage_size());
    auto storage = std::vector<std::byte>(storage_size);
    auto* const pipeline = crv_pipeline_construct(storage.data());

    auto values = std::vector<crv_input_value_t>(4);
    values[1] = {.type = CRV_EV_SYN, .code = CRV_SYN_REPORT, .value = 0};
    auto const result = crv_pipeline_process(pipeline, values.data(), 2, 4, 2, 1);
    auto const actual = std::tuple{result.status, result.count};
    auto const expected = std::tuple{crv_u32_t{CRV_PIPELINE_RESULT_INACTIVE}, crv_u32_t{2}};

    EXPECT_EQ(actual, expected);

    crv_pipeline_destroy(pipeline);
}

TEST(kernel_pipeline_test, exposes_split_report_bypass_status_through_c_bridge)
{
    auto const storage_size = static_cast<std::size_t>(crv_pipeline_storage_size());
    auto storage = std::vector<std::byte>(storage_size);
    auto* const pipeline = crv_pipeline_construct(storage.data());

    auto values = std::vector<crv_input_value_t>(4);
    auto const result = crv_pipeline_process(pipeline, values.data(), 2, 4, 3, 1);

    EXPECT_EQ(CRV_PIPELINE_RESULT_SPLIT_REPORT_BYPASSED, result.status);
    EXPECT_EQ(2U, result.count);

    crv_pipeline_destroy(pipeline);
}

struct bypass_case_t
{
    pipeline_t::mode_t initial_mode;
    pipeline_t::mode_t expected_mode;
};

struct kernel_pipeline_bypass_test_t : TestWithParam<bypass_case_t>
{
    using mode_t = pipeline_t::mode_t;
    using config_t = pipeline_t::config_t;
    using gain_t = pipeline_t::gain_t;
    using state_t = pipeline_t::state_t;

    std::vector<std::byte> storage = std::vector<std::byte>(crv_pipeline_storage_size());
    crv_pipeline_t* pipeline = crv_pipeline_construct(storage.data());
    pipeline_t& sut = *reinterpret_cast<pipeline_t*>(pipeline);

    ~kernel_pipeline_bypass_test_t() override { crv_pipeline_destroy(pipeline); }
};

bypass_case_t const bypass_cases[] = {
    {pipeline_t::mode_t::unconfigured, pipeline_t::mode_t::unconfigured},
    {pipeline_t::mode_t::bypassed, pipeline_t::mode_t::bypassed},
    {pipeline_t::mode_t::active, pipeline_t::mode_t::bypassed},
};
INSTANTIATE_TEST_SUITE_P(modes, kernel_pipeline_bypass_test_t, ValuesIn(bypass_cases));

TEST_P(kernel_pipeline_bypass_test_t, forwards_bypass_to_the_pipeline_in_c_owned_storage)
{
    // seed only the mode to exercise the bridge, without evaluating an unvalidated runtime
    sut.commit_configuration(
        [&](config_t&, gain_t&, state_t&, mode_t& mode) noexcept { mode = GetParam().initial_mode; });

    crv_pipeline_bypass(pipeline);

    EXPECT_EQ(sut.mode(), GetParam().expected_mode);
}

} // namespace
} // namespace crv
