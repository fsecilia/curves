// SPDX-License-Identifier: MIT

/// \file
/// \brief error for an individual authored curve parameter
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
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

} // namespace crv::model::curves
