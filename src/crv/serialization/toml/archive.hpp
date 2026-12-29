// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/serialization/toml/reader_adapter.hpp>
#include <crv/serialization/toml/unread_settings.hpp>
#include <crv/serialization/toml/writer_adapter.hpp>
#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <toml++/toml.hpp>
#include <vector>

namespace crv::serialization::tomlpp {

struct archive_t
{
    static constexpr auto file_extension = std::string_view{".toml"};

    using document_t = toml::table;
    using read_nodes_t = tomlpp::read_nodes_t;
    using unread_settings_t = std::vector<unread_setting_t>;

    /// comment written above every document, without comment markers; may span lines; omitted if empty
    std::string header = {};

    auto create_empty_document() const -> document_t;
    auto read_document(std::filesystem::path const& path) const -> document_t;
    auto read_document(std::istream& in) const -> document_t;
    auto write_document(document_t const& document, std::ostream& out) const -> void;

    /// replaces the file with the document, or leaves it as it was
    ///
    /// The document goes to a temporary file in the same directory, which is then renamed over the original. A failed
    /// write cannot truncate the original. This does not sync to disk, so it does not promise that the new contents
    /// survive a power loss. If the path is a symlink, the file it leads to is replaced, and the link is kept.
    ///
    /// \throws io_x if the file cannot be replaced
    auto write_document(document_t const& document, std::filesystem::path const& path) const -> void;

    /// creates an adapter that records what it reads in read_nodes
    auto create_reader_adapter(document_t const& document, read_nodes_t& read_nodes) const -> reader_adapter_t;
    auto create_writer_adapter(document_t& document) const -> writer_adapter_t;

    auto find_unread_settings(document_t const& document, read_nodes_t const& read_nodes) const -> unread_settings_t;
};

} // namespace crv::serialization::tomlpp
