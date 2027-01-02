// SPDX-License-Identifier: MIT

/// \file
/// \brief adapts transition continuity to model reflection
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/sequential_enum_name_map.hpp>
#include <crv/transitions/continuity.hpp>

namespace crv::reflection {

/// exposes transition continuity through generic config reflection
template <> struct enum_t<transitions::continuity_t>
{
    static constexpr auto map = sequential_enum_name_map<transitions::continuity_t>("c1", "c2", "c3", "cinfinity");
};

} // namespace crv::reflection
