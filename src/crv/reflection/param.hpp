// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/reflection/constraints.hpp>
#include <cassert>
#include <cmath>
#include <concepts>
#include <string_view>
#include <utility>

namespace crv::reflection {

/// named reflection wrapper
///
/// This type wraps a value to imbue it with named reflection and an optional constraint.
///
/// A floating-point value must be finite. Constraints cannot enforce this, because clamping returns NaN unchanged.
/// Whatever accepts outside input must reject nonfinite values before they get here.
template <typename t_value_t, typename constraint_t = constraints::none_t> class param_t
{
public:
    using value_t = t_value_t;

    /// \pre value is finite
    constexpr param_t(std::string_view name, value_t value)
        requires std::is_default_constructible_v<constraint_t>
        : param_t{name, std::move(value), constraint_t{}}
    {}

    /// \pre value is finite
    constexpr param_t(std::string_view name, value_t value, constraint_t constraint)
        : name_{name}, value_{constraint(value)}, constraint_{std::move(constraint)}
    {
        assert(is_finite(value) && "param_t: value must be finite");
    }

    constexpr auto name() const noexcept -> std::string_view { return name_; }
    constexpr auto value() const noexcept -> value_t { return value_; }

    /// \pre value is finite
    constexpr auto value(value_t value) noexcept -> bool
    {
        assert(is_finite(value) && "param_t: value must be finite");

        auto constrained_value = constraint_(std::move(value));
        value_ = std::move(constrained_value);
        return constrained_value != value;
    }

    constexpr auto constraint() const noexcept -> constraint_t const& { return constraint_; }

    /// tests whether applying the constraint again would leave the value unchanged
    ///
    /// A value can violate the constraint that admitted it. Clamping returns NaN unchanged, and NaN never equals
    /// itself, so NaN is always a violation.
    constexpr auto satisfies_constraint() const noexcept -> bool { return constraint_(value_) == value_; }

    constexpr auto reflect(this auto&& self, auto&& inspector) -> decltype(auto)
    {
        inspector.inspect(std::forward<decltype(self)>(self));
        return std::forward<decltype(inspector)>(inspector);
    }

    constexpr auto operator==(param_t const&) const noexcept -> bool = default;

private:
    static constexpr auto is_finite(value_t const& value) noexcept -> bool
    {
        if constexpr (std::floating_point<value_t>) return std::isfinite(value);
        else return true;
    }

    std::string_view name_;
    value_t value_;
    constraint_t constraint_;
};

} // namespace crv::reflection
