// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <string>
#include <toml++/toml.hpp>
#include <unordered_set>
#include <vector>

namespace crv::serialization::tomlpp {

/// nodes of a document that a reader has read a setting from or entered as a section
using read_nodes_t = std::unordered_set<toml::node const*>;

/// setting or section that nothing read
struct unread_setting_t
{
    std::string path; // dotted, from the root of the document
    int_t line{};

    auto operator==(unread_setting_t const&) const noexcept -> bool = default;
};

/// finds what is in document but not in read_nodes, in line order
///
/// A section that was never entered is reported once, rather than once for each setting in it. A section without any
/// settings is not reported, because ignoring it loses nothing.
auto find_unread_settings(toml::table const& document, read_nodes_t const& read_nodes) -> std::vector<unread_setting_t>;

} // namespace crv::serialization::tomlpp
