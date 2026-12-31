// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <QString>
#include <memory>
#include <stdexcept>
#include <utility>
#include <variant>

namespace crv::qt {

/// mathematical target that the compiler would fit a spline to
using retained_target_t = pipeline::configuration::retained_target_composition_t::retained_target_t;

/// target of a successful preview, which is shared and never null
///
/// A copy shares the same target and its quadrature cache. There is no move, because it would leave a null behind.
class previewed_target_t
{
public:
    using handle_t = std::shared_ptr<retained_target_t const>;

    /// \throws std::runtime_error if target is null
    explicit previewed_target_t(handle_t target) : target_{std::move(target)}
    {
        if (!target_) throw std::runtime_error{"a successful curve preview must have a target"};
    }

    previewed_target_t(previewed_target_t const&) = default;
    auto operator=(previewed_target_t const&) -> previewed_target_t& = default;
    ~previewed_target_t() = default;

    auto operator*() const noexcept -> retained_target_t const& { return *target_; }
    auto operator->() const noexcept -> retained_target_t const* { return target_.get(); }

private:
    handle_t target_;
};

/// reason that nothing can be previewed, translated for display
struct curve_preview_failure_t
{
    QString message;

    auto operator==(curve_preview_failure_t const&) const noexcept -> bool = default;
};

/// outcome of the latest attempt to construct the previewed target
///
/// Exactly one state holds at a time, so a target can never be paired with the diagnostic of another construction. A
/// default preview holds neither, because no construction has completed. That is an ordinary state, not a failure.
struct curve_preview_t
{
    std::variant<std::monostate, previewed_target_t, curve_preview_failure_t> state;

    /// returns null unless construction succeeded
    auto target() const noexcept -> retained_target_t const*
    {
        auto const* const previewed = std::get_if<previewed_target_t>(&state);
        return previewed ? &**previewed : nullptr;
    }

    /// returns null unless construction failed
    auto failure() const noexcept -> curve_preview_failure_t const*
    {
        return std::get_if<curve_preview_failure_t>(&state);
    }
};

} // namespace crv::qt
