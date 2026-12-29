// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "unread_settings.hpp"
#include <algorithm>

namespace crv::serialization::tomlpp {
namespace {

auto contains_setting(toml::node const& node) -> bool
{
    auto const* const table = node.as_table();
    if (!table) return true;
    return std::ranges::any_of(*table, [](auto const& entry) { return contains_setting(entry.second); });
}

auto collect(toml::table const& table, read_nodes_t const& read_nodes, std::string const& prefix,
    std::vector<unread_setting_t>& result) -> void
{
    for (auto const& [key, node] : table)
    {
        auto const path = prefix + std::string{key.str()};
        if (!read_nodes.contains(&node))
        {
            if (contains_setting(node)) result.push_back({.path = path, .line = int_t{key.source().begin.line}});
        }
        else if (auto const* const section = node.as_table()) collect(*section, read_nodes, path + ".", result);
    }
}

} // namespace

auto find_unread_settings(toml::table const& document, read_nodes_t const& read_nodes) -> std::vector<unread_setting_t>
{
    auto result = std::vector<unread_setting_t>{};
    collect(document, read_nodes, "", result);
    std::ranges::stable_sort(result, {}, &unread_setting_t::line);
    return result;
}

} // namespace crv::serialization::tomlpp
