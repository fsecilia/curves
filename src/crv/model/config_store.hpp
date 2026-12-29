// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/serialization/exceptions.hpp>
#include <crv/serialization/toml/toml.hpp>
#include <filesystem>
#include <system_error>
#include <utility>

namespace crv::model {

/// loads and saves the config file
class config_store_t
{
public:
    using deserializer_t = serialization::tomlpp::deserializer_t;
    using serializer_t = serialization::tomlpp::serializer_t;

    explicit config_store_t(std::filesystem::path path) noexcept
        : config_store_t{std::move(path), deserializer_t{}, serializer_t{}}
    {}

    config_store_t(std::filesystem::path path, deserializer_t deserializer, serializer_t serializer) noexcept
        : path_{std::move(path)}, deserializer_{std::move(deserializer)}, serializer_{std::move(serializer)}
    {}

    /// reads the config; returns the default if the file does not exist
    ///
    /// \throws io_x if the path cannot be checked
    /// \throws parse_x if the file cannot be read or is malformed
    [[nodiscard]] auto load() const -> root_t
    {
        auto root = root_t{};
        if (file_exists()) deserializer_(path_, root);
        return root;
    }

    /// reads the config; writes and returns the default if the file does not exist
    ///
    /// An existing file is never overwritten here, so loading cannot discard local edits.
    [[nodiscard]] auto load_or_create() const -> root_t
    {
        auto root = load();
        if (!file_exists()) save(root);
        return root;
    }

    /// writes the config, creating the directory if needed
    ///
    /// \throws io_x if the directory cannot be created or the file cannot be written
    auto save(root_t const& root) const -> void
    {
        auto const directory = path_.parent_path();
        auto error = std::error_code{};
        std::filesystem::create_directories(directory, error);
        if (error)
        {
            throw serialization::io_x{"failed to create directory: " + directory.string() + ": " + error.message()};
        }

        serializer_(root, path_);
    }

private:
    auto file_exists() const -> bool
    {
        auto error = std::error_code{};
        auto const result = std::filesystem::exists(path_, error);
        if (error) throw serialization::io_x{"failed to access file: " + path_.string() + ": " + error.message()};
        return result;
    }

    std::filesystem::path path_;
    deserializer_t deserializer_;
    serializer_t serializer_;
};

} // namespace crv::model
