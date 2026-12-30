// SPDX-License-Identifier: MIT

/// \file
/// \brief runs an operation in a child process with a wall-clock limit
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/io/unique_fd.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <chrono>
#include <concepts>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <expected>
#include <fcntl.h>
#include <functional>
#include <iostream>
#include <poll.h>
#include <span>
#include <sys/types.h>
#include <sys/wait.h>
#include <system_error>
#include <type_traits>
#include <unistd.h>
#include <utility>

namespace crv::performance {

enum class isolated_run_error_reason_t : uint8_t
{
    timed_out,
    signaled,
    exited, // ended without sending a result
};

/// describes a child that did not return a result
struct isolated_run_error_t
{
    isolated_run_error_reason_t reason;
    int_t detail = 0; // signal number or exit status

    constexpr auto operator==(isolated_run_error_t const&) const noexcept -> bool = default;
};

namespace detail {

[[noreturn]] inline auto throw_errno(char const* operation) -> void
{
    throw std::system_error{errno, std::generic_category(), operation};
}

/// owns a child process, which it kills and reaps on destruction
class child_process_t
{
public:
    explicit child_process_t(pid_t pid) noexcept : pid_{pid} {}

    child_process_t(child_process_t const&) = delete;
    auto operator=(child_process_t const&) -> child_process_t& = delete;

    ~child_process_t()
    {
        if (pid_ <= 0) return;
        ::kill(pid_, SIGKILL);
        while (::waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
    }

    /// blocks until the child ends and returns its wait status
    auto wait() -> int
    {
        auto status = 0;
        while (::waitpid(pid_, &status, 0) < 0)
        {
            if (errno != EINTR) throw_errno("waitpid");
        }
        pid_ = 0;
        return status;
    }

private:
    pid_t pid_;
};

inline auto write_all(int fd, std::span<std::byte const> bytes) -> void
{
    while (!bytes.empty())
    {
        auto const count = ::write(fd, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw_errno("write");
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
}

enum class read_status_t : uint8_t
{
    complete,
    ended,
    timed_out,
};

/// fills the buffer unless the writer ends or the deadline passes first
inline auto read_all(int fd, std::span<std::byte> bytes, std::chrono::steady_clock::time_point deadline)
    -> read_status_t
{
    using namespace std::chrono_literals;

    while (!bytes.empty())
    {
        auto const remaining
            = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining <= 0ms) return read_status_t::timed_out;

        // poll takes an int, so a long wait is split
        auto descriptor = pollfd{.fd = fd, .events = POLLIN, .revents = 0};
        auto const ready = ::poll(&descriptor, 1, static_cast<int>(std::min(remaining, 60'000ms).count()));
        if (ready < 0 && errno != EINTR) throw_errno("poll");
        if (ready <= 0) continue;

        auto const count = ::read(fd, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw_errno("read");
        if (count == 0) return read_status_t::ended;
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    return read_status_t::complete;
}

} // namespace detail

/// runs an operation in a child process and returns its result, or how the child ended
///
/// The operation itself is unmodified: nothing in it polls for the deadline. A crash or a failed assertion ends only
/// the child. An exception that escapes the operation is written to stderr and ends the child without a result.
///
/// \pre the calling process has one thread
/// \throws std::system_error if the child cannot be created or observed
template <std::invocable operation_t>
    requires std::is_trivially_copyable_v<std::invoke_result_t<operation_t>>
auto run_isolated(std::chrono::milliseconds time_limit, operation_t&& operation)
    -> std::expected<std::invoke_result_t<operation_t>, isolated_run_error_t>
{
    using enum isolated_run_error_reason_t;
    using result_t = std::invoke_result_t<operation_t>;
    using bytes_t = std::array<std::byte, sizeof(result_t)>;

    int pipe_fds[2];
    if (::pipe2(pipe_fds, O_CLOEXEC) < 0) detail::throw_errno("pipe2");
    auto reader = unique_fd_t{pipe_fds[0]};
    auto writer = unique_fd_t{pipe_fds[1]};

    // the child would otherwise hold a second copy of anything still buffered
    std::cout.flush();
    std::cerr.flush();

    auto const deadline = std::chrono::steady_clock::now() + time_limit;
    auto const pid = ::fork();
    if (pid < 0) detail::throw_errno("fork");
    if (pid == 0)
    {
        // _exit skips the parent's destructors and exit handlers
        auto status = EXIT_FAILURE;
        try
        {
            reader.reset();
            auto const bytes = std::bit_cast<bytes_t>(std::invoke(std::forward<operation_t>(operation)));
            detail::write_all(writer.get(), bytes);
            status = EXIT_SUCCESS;
        }
        catch (std::exception const& exception)
        {
            std::cerr << "isolated run failed: " << exception.what() << std::endl;
        }
        ::_exit(status);
    }

    auto child = detail::child_process_t{pid};
    writer.reset();

    auto bytes = bytes_t{};
    switch (detail::read_all(reader.get(), bytes, deadline))
    {
        case detail::read_status_t::timed_out: return std::unexpected{isolated_run_error_t{.reason = timed_out}};
        case detail::read_status_t::ended:
        {
            auto const status = child.wait();
            if (WIFSIGNALED(status))
            {
                return std::unexpected{isolated_run_error_t{.reason = signaled, .detail = WTERMSIG(status)}};
            }
            return std::unexpected{isolated_run_error_t{.reason = exited, .detail = WEXITSTATUS(status)}};
        }
        case detail::read_status_t::complete: return std::bit_cast<result_t>(bytes);
    }
    std::unreachable();
}

} // namespace crv::performance
