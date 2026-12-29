// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "deserializer.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <sstream>

namespace crv::serialization {
namespace {

struct serialization_deserializer_test_t : Test
{
    struct document_t
    {
        int_t id = 0;
        constexpr auto operator==(document_t const&) const noexcept -> bool = default;
    };
    document_t read_document{5};

    struct reader_adapter_t
    {
        int_t id = 0;
        constexpr auto operator==(reader_adapter_t const&) const noexcept -> bool = default;
    };
    reader_adapter_t reader_adapter{7};

    struct reader_t
    {
        int_t id = 0;
        constexpr auto operator==(reader_t const&) const noexcept -> bool = default;
    };
    reader_t reader{11};

    struct read_nodes_t
    {
        int_t id = 0;
        constexpr auto operator==(read_nodes_t const&) const noexcept -> bool = default;
    };
    read_nodes_t read_nodes{13};

    struct unread_settings_t
    {
        int_t id = 0;
        constexpr auto operator==(unread_settings_t const&) const noexcept -> bool = default;
    };
    unread_settings_t unread_settings{17};

    struct mock_archive_t
    {
        virtual ~mock_archive_t() = default;

        MOCK_METHOD(reader_adapter_t, create_reader_adapter, (document_t document, read_nodes_t& read_nodes), (const));
        MOCK_METHOD(
            unread_settings_t, find_unread_settings, (document_t document, read_nodes_t const& read_nodes), (const));
        MOCK_METHOD(document_t, read_document_path, (std::filesystem::path const& path), (const));
        MOCK_METHOD(document_t, read_document_istream, (std::istream & out), (const));
    };
    StrictMock<mock_archive_t> mock_archive;

    struct archive_t
    {
        using read_nodes_t = read_nodes_t;
        using unread_settings_t = unread_settings_t;

        mock_archive_t* mock = nullptr;

        auto create_reader_adapter(document_t document, read_nodes_t& read_nodes) const -> reader_adapter_t
        {
            return mock->create_reader_adapter(document, read_nodes);
        }

        auto find_unread_settings(document_t document, read_nodes_t const& read_nodes) const -> unread_settings_t
        {
            return mock->find_unread_settings(document, read_nodes);
        }

        auto read_document(std::filesystem::path path) const -> document_t { return mock->read_document_path(path); }
        auto read_document(std::istream& in) const -> document_t { return mock->read_document_istream(in); }
    };

    struct mock_reader_factory_t
    {
        virtual ~mock_reader_factory_t() = default;

        MOCK_METHOD(reader_t, create_reader, (reader_adapter_t const& reader_adapter), (const));
    };
    StrictMock<mock_reader_factory_t> mock_reader_factory;

    struct reader_factory_t
    {
        mock_reader_factory_t* mock = nullptr;
        auto create_reader(reader_adapter_t const& reader_adapter) const -> reader_t
        {
            return mock->create_reader(reader_adapter);
        }
    };

    struct mock_reflected_t
    {
        virtual ~mock_reflected_t() = default;
        MOCK_METHOD(void, reflect, (reader_t reader), (const));
    };
    StrictMock<mock_reflected_t> mock_obj;

    struct reflected_t
    {
        mock_reflected_t* mock = nullptr;
        auto reflect(reader_t reader) const -> void { mock->reflect(reader); }
    };
    reflected_t obj{&mock_obj};

    using sut_t = deserializer_t<archive_t, reader_factory_t>;
    InSequence const sequence;
    sut_t sut{archive_t{&mock_archive}, reader_factory_t{&mock_reader_factory}};
};

TEST_F(serialization_deserializer_test_t, serialize_to_path)
{
    auto const path = std::filesystem::path{"path"};

    EXPECT_CALL(mock_archive, read_document_path(path)).WillOnce(Return(read_document));
    EXPECT_CALL(mock_archive, create_reader_adapter(read_document, _))
        .WillOnce(DoAll(SetArgReferee<1>(read_nodes), Return(reader_adapter)));
    EXPECT_CALL(mock_reader_factory, create_reader(reader_adapter)).WillOnce(Return(reader));
    EXPECT_CALL(mock_obj, reflect(reader));
    EXPECT_CALL(mock_archive, find_unread_settings(read_document, read_nodes)).WillOnce(Return(unread_settings));

    EXPECT_EQ(sut(path, obj), unread_settings);
}

TEST_F(serialization_deserializer_test_t, serialize_to_stream)
{
    auto in = std::istringstream{};

    EXPECT_CALL(mock_archive, read_document_istream(Ref(in))).WillOnce(Return(read_document));
    EXPECT_CALL(mock_archive, create_reader_adapter(read_document, _))
        .WillOnce(DoAll(SetArgReferee<1>(read_nodes), Return(reader_adapter)));
    EXPECT_CALL(mock_reader_factory, create_reader(reader_adapter)).WillOnce(Return(reader));
    EXPECT_CALL(mock_obj, reflect(reader));
    EXPECT_CALL(mock_archive, find_unread_settings(read_document, read_nodes)).WillOnce(Return(unread_settings));

    EXPECT_EQ(sut(in, obj), unread_settings);
}

} // namespace
} // namespace crv::serialization
