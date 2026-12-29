// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <filesystem>
#include <istream>
#include <utility>

namespace crv::serialization {

template <typename archive_t, typename reader_factory_t> class deserializer_t
{
public:
    explicit deserializer_t(archive_t archive = {}, reader_factory_t reader_factory = {}) noexcept
        : archive_{std::move(archive)}, reader_factory_{std::move(reader_factory)}
    {}

    using unread_settings_t = archive_t::unread_settings_t;

    /// reads obj from path; returns what is in the document but was not read
    template <typename reflected_t>
    auto operator()(std::filesystem::path const& path, reflected_t& obj) const -> unread_settings_t
    {
        return deserialize(path, obj);
    }

    /// reads obj from in; returns what is in the document but was not read
    template <typename reflected_t> auto operator()(std::istream& in, reflected_t& obj) const -> unread_settings_t
    {
        return deserialize(in, obj);
    }

private:
    template <typename in_t, typename reflected_t>
    auto deserialize(in_t&& in, reflected_t& obj) const -> unread_settings_t
    {
        auto const document = archive_.read_document(std::forward<in_t>(in));
        auto read_nodes = typename archive_t::read_nodes_t{};
        auto reader = reader_factory_.create_reader(archive_.create_reader_adapter(document, read_nodes));
        obj.reflect(reader);
        return archive_.find_unread_settings(document, read_nodes);
    }

    archive_t archive_;
    reader_factory_t reader_factory_;
};

} // namespace crv::serialization
