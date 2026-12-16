// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace crv {

/// carries a diagnostic value through hosted code that cannot continue
///
/// Diagnostics are ordinary values. They are compared, stored, and returned without this type, which exists only while
/// one is being thrown. Each diagnostic type gets a distinct exception type, so a handler catches exactly the failures
/// it understands.
///
/// The text returned by what() comes from diagnostic_message(diagnostic_t const&), found by argument-dependent lookup.
/// It is untranslated and meant for handlers that know only the standard base. Consumers that present a failure should
/// read the diagnostic instead.
///
/// The diagnostic must be nothrow-copyable, because a copy that throws during exception handling terminates the
/// program.
template <typename t_diagnostic_t>
    requires std::is_nothrow_copy_constructible_v<t_diagnostic_t>
class diagnostic_exception_t final : public std::runtime_error
{
public:
    using diagnostic_t = t_diagnostic_t;

    explicit diagnostic_exception_t(diagnostic_t diagnostic)
        : std::runtime_error{diagnostic_message(diagnostic)}, diagnostic_{std::move(diagnostic)}
    {}

    [[nodiscard]] auto diagnostic() const noexcept -> diagnostic_t const& { return diagnostic_; }

private:
    diagnostic_t diagnostic_;
};

} // namespace crv
