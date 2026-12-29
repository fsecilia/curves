// SPDX-License-Identifier: MIT

/// \file
/// \brief constraints on individual authored curve parameters
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/reflection/param.hpp>
#include <optional>
#include <string_view>

namespace crv::model::curves {

/// identifies an authored parameter whose value cannot be used
///
/// The name comes from the parameter's reflected definition, which names it with a string literal.
struct authored_parameter_error_t
{
    std::string_view parameter;

    constexpr auto operator==(authored_parameter_error_t const&) const noexcept -> bool = default;
};

/// keeps the first inspected parameter that violates its own constraint
struct constraint_inspector_t
{
    std::optional<authored_parameter_error_t> error;

    template <typename param_t> constexpr auto inspect(param_t const& param) -> void
    {
        if (!error && !param.satisfies_constraint()) error = authored_parameter_error_t{.parameter = param.name()};
    }
};

/// finds the first authored parameter that violates its own constraint
///
/// This checks the ranges an author may choose from. It says nothing about relationships between parameters, which
/// belong to the mathematical curve.
template <typename config_t>
constexpr auto find_authored_parameter_error(config_t const& config) -> std::optional<authored_parameter_error_t>
{
    auto inspector = constraint_inspector_t{};
    config.reflect(inspector);
    return inspector.error;
}

} // namespace crv::model::curves
