// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/config.hpp>
#include <crv/serialization/toml/toml.hpp>
#include <filesystem>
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
    [[nodiscard]] auto load() const -> root_t
    {
        auto root = root_t{};
        if (std::filesystem::exists(path_)) deserializer_(path_, root);
        return root;
    }

    /// reads the config; writes and returns the default if the file does not exist
    ///
    /// An existing file is never overwritten here, so loading cannot discard local edits.
    [[nodiscard]] auto load_or_create() const -> root_t
    {
        auto root = load();
        if (!std::filesystem::exists(path_)) save(root);
        return root;
    }

    /// writes the config, creating the directory if needed
    auto save(root_t const& root) const -> void
    {
        std::filesystem::create_directories(path_.parent_path());
        serializer_(root, path_);
    }

private:
    std::filesystem::path path_;
    deserializer_t deserializer_;
    serializer_t serializer_;
};

} // namespace crv::model
