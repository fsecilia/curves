// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "isolated_run.hpp"
#include <crv/test/test.hpp>
#include <stdexcept>
#include <thread>

namespace crv::performance {
namespace {

using namespace std::chrono_literals;

struct isolated_run_integration_test_t : Test
{
    using reason_t = isolated_run_error_reason_t;

    static constexpr auto generous_limit = 10s;

    // larger than a pipe's default capacity, so it takes several reads and writes
    using large_result_t = std::array<int_t, 1 << 15>;
};

TEST_F(isolated_run_integration_test_t, returns_the_result)
{
    EXPECT_EQ(run_isolated(generous_limit, [] { return int_t{42}; }), int_t{42});
}

TEST_F(isolated_run_integration_test_t, returns_a_result_larger_than_the_pipe)
{
    auto expected = large_result_t{};
    std::ranges::generate(expected, [value = int_t{}]() mutable { return value++; });
    EXPECT_TRUE(run_isolated(generous_limit, [&] { return expected; }) == expected);
}

TEST_F(isolated_run_integration_test_t, leaves_the_callers_state_unchanged)
{
    auto state = int_t{1};
    static_cast<void>(run_isolated(generous_limit, [&] { return state = 2; }));
    EXPECT_EQ(state, 1);
}

TEST_F(isolated_run_integration_test_t, reports_a_timeout)
{
    auto const result = run_isolated(20ms, [] {
        std::this_thread::sleep_for(generous_limit);
        return int_t{};
    });
    EXPECT_EQ(result, std::unexpected(isolated_run_error_t{.reason = reason_t::timed_out}));
}

TEST_F(isolated_run_integration_test_t, reports_a_signal)
{
    auto const result = run_isolated(generous_limit, [] {
        ::kill(::getpid(), SIGKILL);
        return int_t{};
    });
    EXPECT_EQ(result, std::unexpected(isolated_run_error_t{.reason = reason_t::signaled, .detail = SIGKILL}));
}

TEST_F(isolated_run_integration_test_t, reports_an_escaped_exception_as_an_exit)
{
    auto const result
        = run_isolated(generous_limit, [] [[noreturn]] () -> int_t { throw std::runtime_error{"expected"}; });
    EXPECT_EQ(result, std::unexpected(isolated_run_error_t{.reason = reason_t::exited, .detail = EXIT_FAILURE}));
}

} // namespace
} // namespace crv::performance
