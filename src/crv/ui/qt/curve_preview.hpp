// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/composed_curve.hpp>
#include <QString>
#include <variant>

namespace crv::qt {

using composed_curve_t = model::curves::composed_curve_t<model::curves::composed_curve_variant_t<float_t>>;

/// reason no curve can be previewed, translated for display
struct curve_preview_failure_t
{
    QString message;

    auto operator==(curve_preview_failure_t const&) const noexcept -> bool = default;
};

/// outcome of the latest attempt to construct the previewed curve
///
/// Exactly one state holds at a time, so a curve can never be paired with the diagnostic of another construction. A
/// default preview holds neither, because no construction has completed. That is an ordinary state, not a failure.
struct curve_preview_t
{
    std::variant<std::monostate, composed_curve_t, curve_preview_failure_t> state;

    /// returns null unless construction succeeded
    auto curve() const noexcept -> composed_curve_t const* { return std::get_if<composed_curve_t>(&state); }

    /// returns null unless construction failed
    auto failure() const noexcept -> curve_preview_failure_t const*
    {
        return std::get_if<curve_preview_failure_t>(&state);
    }
};

} // namespace crv::qt
