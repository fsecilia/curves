// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/concepts.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/serialization/toml/concepts.hpp>
#include <crv/serialization/toml/error_reporting.hpp>
#include <crv/serialization/toml/unread_settings.hpp>
#include <cmath>
#include <concepts>
#include <format>
#include <optional>
#include <string_view>
#include <toml++/toml.hpp>

namespace crv::serialization::tomlpp {

/// adapts toml reader to serialization::reader_t
///
/// It records the settings it reads and the sections it enters, so that a caller can find what nothing read.
class reader_adapter_t
{
public:
    /// \pre table and read_nodes outlive this adapter and every section adapter it returns
    explicit reader_adapter_t(toml::table const& table, read_nodes_t& read_nodes) noexcept
        : table_{table}, read_nodes_{read_nodes}
    {}

    /// reads dst under key if present; reports error if types do not match or value is not finite
    ///
    /// Toml has literals for nan and inf, but no setting has a use for them. Constraints would pass nan through and
    /// silently clamp inf.
    ///
    /// \throws if key is present, but types do not match
    /// \throws if key is present, but is a nonfinite float
    /// \returns true if key is present and matches type
    template <is_toml_primitive value_t> auto read(std::string_view key, value_t& dst) -> bool
    {
        auto* node = table_.get(key);
        if (!node) return false;

        auto value = node->value<value_t>();
        if (!value) report_error(std::format("type mismatch for key \"{}\"", key), node->source());
        if constexpr (std::floating_point<value_t>)
        {
            if (!std::isfinite(*value))
            {
                report_error(std::format("value for key \"{}\" is not finite", key), node->source());
            }
        }

        dst = std::move(*value);
        read_nodes_.insert(node);
        return true;
    }

    /// reads dst under key if present; reports error if types do not match
    ///
    /// \throws if key is present, but is not an enum
    /// \throws if key is present, but not a member of enum
    /// \returns true if key is present and matches enum type and value is valid enum member
    template <is_enum enum_t> auto read(std::string_view key, enum_t& dst) -> bool
    {
        auto* node = table_.get(key);
        if (!node) return false;

        auto const name = node->value<std::string_view>();
        if (!name) report_error(std::format("type mismatch for enum key \"{}\"", key), node->source());

        auto const value = reflection::from_string<enum_t>(*name);
        if (!value) report_error(std::format("invalid value \"{}\" for enum \"{}\"", *name, key), node->source());

        dst = *value;
        read_nodes_.insert(node);
        return true;
    }

    /// nests into section if present; reports error if type is not a section
    ///
    /// \throws if section key is present, but does not contain a section
    /// \returns nested reader if section is present, nullopt otherwise
    [[nodiscard]] auto get_section(std::string_view key) -> std::optional<reader_adapter_t>
    {
        if (auto* node = table_.get(key))
        {
            auto* const sub_table = node->as_table();
            if (!sub_table) report_error(std::format("expected table/section for key \"{}\"", key), node->source());

            read_nodes_.insert(node);
            return reader_adapter_t{*sub_table, read_nodes_};
        }
        return std::nullopt;
    }

private:
    toml::table const& table_;
    read_nodes_t& read_nodes_;
};

} // namespace crv::serialization::tomlpp
