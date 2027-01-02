// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "continuity_reflection.hpp"
#include <crv/test/test.hpp>
#include <array>
#include <optional>
#include <string_view>

namespace crv::transitions {
namespace {

using reflection::from_string;
using reflection::to_string;

static_assert(std::array<std::string_view, 4>{"c1", "c2", "c3", "cinfinity"} == reflection::enum_t<continuity_t>::map);

static_assert("c1" == to_string(continuity_t::c1));
static_assert("c2" == to_string(continuity_t::c2));
static_assert("c3" == to_string(continuity_t::c3));
static_assert("cinfinity" == to_string(continuity_t::cinfinity));
static_assert(std::nullopt == to_string(static_cast<continuity_t>(-1)));
static_assert(std::nullopt == to_string(static_cast<continuity_t>(4)));

static_assert(continuity_t::c1 == from_string<continuity_t>("c1"));
static_assert(continuity_t::c2 == from_string<continuity_t>("c2"));
static_assert(continuity_t::c3 == from_string<continuity_t>("c3"));
static_assert(continuity_t::cinfinity == from_string<continuity_t>("cinfinity"));
static_assert(std::nullopt == from_string<continuity_t>("c4"));

} // namespace
} // namespace crv::transitions
