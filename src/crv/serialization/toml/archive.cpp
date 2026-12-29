// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "archive.hpp"
#include <crv/serialization/exceptions.hpp>
#include <crv/serialization/toml/error_reporting.hpp>
#include <fstream>
#include <sstream>
#include <system_error>

namespace crv::serialization::tomlpp {
namespace {

/// follows symlinks to the file they lead to, even if it does not exist yet
auto follow_symlinks(std::filesystem::path const& path) -> std::filesystem::path
{
    static constexpr auto max_links = 40; // same limit that linux uses

    auto result = path;
    for (auto link = 0; link < max_links; ++link)
    {
        auto error = std::error_code{};
        if (!std::filesystem::is_symlink(result, error)) return result;

        auto const target = std::filesystem::read_symlink(result, error);
        if (error) throw io_x{"failed to read symlink: " + result.string() + ": " + error.message()};

        // a relative target starts from the directory of the link; an absolute one replaces it
        result = result.parent_path() / target;
    }
    throw io_x{"too many symlinks: " + path.string()};
}

/// writes each line as a comment, then a blank line; writes nothing if header is empty
auto write_header(std::string const& header, std::ostream& out) -> void
{
    if (header.empty()) return;

    auto lines = std::istringstream{header};
    for (auto line = std::string{}; std::getline(lines, line);) out << "# " << line << '\n';
    out << '\n';
}

/// renames temporary over target, keeping the permissions that target already had
auto replace_file(std::filesystem::path const& temporary, std::filesystem::path const& target) -> void
{
    auto error = std::error_code{};

    auto const target_status = std::filesystem::status(target, error);
    if (std::filesystem::exists(target_status))
    {
        std::filesystem::permissions(temporary, target_status.permissions(), error);
        if (error) throw io_x{"failed to set permissions of file: " + temporary.string() + ": " + error.message()};
    }

    std::filesystem::rename(temporary, target, error);
    if (error) throw io_x{"failed to replace file: " + target.string() + ": " + error.message()};
}

} // namespace

auto archive_t::read_document(std::filesystem::path const& path) const -> document_t
{
    try
    {
        return toml::parse_file(path.c_str());
    }
    catch (toml::parse_error const& exception)
    {
        report_error(exception.what(), exception.source());
    }
}

auto archive_t::read_document(std::istream& in) const -> document_t
{
    try
    {
        return toml::parse(in);
    }
    catch (toml::parse_error const& exception)
    {
        report_error(exception.what());
    }
}

auto archive_t::create_empty_document() const -> document_t
{
    return {};
}

auto archive_t::create_reader_adapter(document_t const& document, read_nodes_t& read_nodes) const -> reader_adapter_t
{
    return reader_adapter_t{document, read_nodes};
}

auto archive_t::create_writer_adapter(document_t& document) const -> writer_adapter_t
{
    return writer_adapter_t{document};
}

auto archive_t::find_unread_settings(document_t const& document, read_nodes_t const& read_nodes) const
    -> unread_settings_t
{
    return tomlpp::find_unread_settings(document, read_nodes);
}

auto archive_t::write_document(document_t const& document, std::ostream& out) const -> void
{
    write_header(header, out);
    out << document;
    if (!out) throw io_x{"failed to write TOML document to output stream"};
}

auto archive_t::write_document(document_t const& document, std::filesystem::path const& path) const -> void
{
    auto const target = follow_symlinks(path);
    auto temporary = target;
    temporary += ".tmp";

    auto out = std::ofstream{temporary};
    if (!out.is_open()) throw io_x{"failed to open file for writing: " + temporary.string()};

    try
    {
        write_document(document, out);
        out << '\n';
        out.close();
        if (!out) throw io_x{"failed to write TOML document to file: " + temporary.string()};

        replace_file(temporary, target);
    }
    catch (...)
    {
        out.close();
        auto ignored = std::error_code{};
        std::filesystem::remove(temporary, ignored);
        throw;
    }
}

} // namespace crv::serialization::tomlpp
