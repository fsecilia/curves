// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "archive.hpp"
#include <crv/test/test.hpp>
#include <iterator>
#include <string>

namespace crv::serialization::tomlpp {
namespace {

struct serialization_tomlpp_archive_test_t : Test
{
    archive_t archive;
};

TEST_F(serialization_tomlpp_archive_test_t, has_correct_extension)
{
    EXPECT_EQ(archive_t::file_extension, ".toml");
}

TEST_F(serialization_tomlpp_archive_test_t, created_empty_document_is_empty)
{
    auto document = archive.create_empty_document();
    EXPECT_TRUE(document.empty());
}

TEST_F(serialization_tomlpp_archive_test_t, stream_round_trip)
{
    auto out_document = archive.create_empty_document();
    out_document.insert("string", "value");
    out_document.insert("int", 7);

    auto stream = std::stringstream{};
    archive.write_document(out_document, stream);

    auto const in_document = archive.read_document(stream);
    EXPECT_STREQ(in_document["string"].value_or(""), "value");
    EXPECT_EQ(in_document["int"].value_or(0), 7);
}

//
// header
//

struct serialization_tomlpp_archive_header_test_t : Test
{
    static auto write(archive_t const& archive) -> std::string
    {
        auto document = archive.create_empty_document();
        document.insert("key", 7);

        auto out = std::ostringstream{};
        archive.write_document(document, out);
        return out.str();
    }
};

TEST_F(serialization_tomlpp_archive_header_test_t, omitted_by_default)
{
    EXPECT_EQ(write(archive_t{}), "key = 7");
}

TEST_F(serialization_tomlpp_archive_header_test_t, comments_every_line)
{
    EXPECT_EQ(write(archive_t{.header = "first\nsecond"}),
        "# first\n"
        "# second\n"
        "\n"
        "key = 7");
}

// --------------------------------------------------------------------------------------------------------------------

struct serialization_tomlpp_archive_test_against_file_t : serialization_tomlpp_archive_test_t
{
    std::filesystem::path const directory = std::filesystem::path{testing::TempDir()} / "archive_test";
    std::filesystem::path const file_path = directory / "file.toml";
    std::filesystem::path const temporary_path = directory / "file.toml.tmp";

    void SetUp() override
    {
        std::filesystem::remove_all(directory);
        std::filesystem::create_directories(directory);
    }

    void TearDown() override { std::filesystem::remove_all(directory); }

    auto create_document(int_t value) const -> archive_t::document_t
    {
        auto document = archive.create_empty_document();
        document.insert("key", value);
        return document;
    }

    auto read_value(std::filesystem::path const& path) const -> int_t
    {
        return archive.read_document(path)["key"].value_or(int_t{0});
    }
};

TEST_F(serialization_tomlpp_archive_test_against_file_t, file_round_trip)
{
    auto out_document = archive.create_empty_document();
    out_document.insert("bool", true);
    out_document.insert("float", 8.0);

    archive.write_document(out_document, file_path);
    ASSERT_TRUE(std::filesystem::exists(file_path));

    auto const in_document = archive.read_document(file_path);
    EXPECT_TRUE(in_document["bool"].value_or(false));
    EXPECT_EQ(in_document["float"].value_or(0.0), 8.0);
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, header_does_not_accumulate)
{
    auto const sut = archive_t{.header = "header"};
    sut.write_document(create_document(3), file_path);
    sut.write_document(sut.read_document(file_path), file_path);

    auto in = std::ifstream{file_path};
    auto const contents = std::string{std::istreambuf_iterator<char>{in}, {}};
    EXPECT_EQ(contents, "# header\n\nkey = 3\n");
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_replaces_existing_file)
{
    archive.write_document(create_document(3), file_path);
    archive.write_document(create_document(5), file_path);
    EXPECT_EQ(read_value(file_path), 5);
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_leaves_no_temporary_file)
{
    archive.write_document(create_document(3), file_path);
    EXPECT_FALSE(std::filesystem::exists(temporary_path));
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_keeps_permissions_of_existing_file)
{
    using std::filesystem::perms;
    auto const expected = perms::owner_read | perms::owner_write;

    archive.write_document(create_document(3), file_path);
    std::filesystem::permissions(file_path, expected);
    archive.write_document(create_document(5), file_path);

    EXPECT_EQ(std::filesystem::status(file_path).permissions(), expected);
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_through_symlinks_replaces_final_target)
{
    auto const target = directory / "dotfiles" / "target.toml";
    auto const middle = directory / "dotfiles" / "middle.toml";
    std::filesystem::create_directories(target.parent_path());
    archive.write_document(create_document(3), target);
    std::filesystem::create_symlink("target.toml", middle); // relative to its own directory
    std::filesystem::create_symlink(middle, file_path);

    archive.write_document(create_document(5), file_path);

    EXPECT_EQ(read_value(target), 5);
    EXPECT_TRUE(std::filesystem::is_symlink(middle));
    EXPECT_TRUE(std::filesystem::is_symlink(file_path));
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_through_dangling_symlink_creates_target)
{
    auto const target = directory / "target.toml";
    std::filesystem::create_symlink(target, file_path);

    archive.write_document(create_document(5), file_path);

    EXPECT_EQ(read_value(target), 5);
    EXPECT_TRUE(std::filesystem::is_symlink(file_path));
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_through_symlink_cycle_throws_io_x)
{
    std::filesystem::create_symlink(file_path, file_path);
    EXPECT_THROW(archive.write_document(create_document(5), file_path), io_x);
}

// a full disk accepts the open, then fails the write
TEST_F(serialization_tomlpp_archive_test_against_file_t, failed_write_leaves_original_unchanged)
{
    auto const full_device = std::filesystem::path{"/dev/full"};
    if (!std::filesystem::exists(full_device)) GTEST_SKIP() << "requires /dev/full";

    archive.write_document(create_document(3), file_path);
    std::filesystem::create_symlink(full_device, temporary_path);

    EXPECT_THROW(archive.write_document(create_document(5), file_path), io_x);

    EXPECT_EQ(read_value(file_path), 3);
    EXPECT_FALSE(std::filesystem::is_symlink(temporary_path));
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_into_missing_directory_throws_io_x)
{
    EXPECT_THROW(archive.write_document(create_document(3), directory / "missing" / "file.toml"), io_x);
}

// a file cannot be renamed over a directory
TEST_F(serialization_tomlpp_archive_test_against_file_t, failed_replacement_throws_io_x_and_removes_temporary_file)
{
    std::filesystem::create_directory(file_path);

    EXPECT_THROW(archive.write_document(create_document(3), file_path), io_x);

    EXPECT_TRUE(std::filesystem::is_directory(file_path));
    EXPECT_FALSE(std::filesystem::exists(temporary_path));
}

TEST_F(serialization_tomlpp_archive_test_against_file_t, write_to_bad_stream_throws_io_x)
{
    auto document = archive.create_empty_document();
    document.insert("key", "value");

    auto closed_stream = std::ofstream{};

    // intentionally leave stream closed and force failure state
    closed_stream.setstate(std::ios::failbit);

    EXPECT_THROW(archive.write_document(document, closed_stream), io_x);
}

} // namespace
} // namespace crv::serialization::tomlpp
