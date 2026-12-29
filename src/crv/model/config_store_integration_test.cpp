// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "config_store.hpp"
#include <crv/test/test.hpp>
#include <fstream>
#include <gmock/gmock.h>
#include <iterator>
#include <string>

namespace crv::model {
namespace {

struct config_store_integration_test_t : Test
{
    using sut_t = config_store_t;

    std::filesystem::path const root_directory
        = std::filesystem::path{testing::TempDir()} / "config_store_integration_test";
    std::filesystem::path const path = root_directory / "nested" / "config.toml";

    sut_t const sut{path};

    config_store_integration_test_t() { std::filesystem::remove_all(root_directory); }
    ~config_store_integration_test_t() override { std::filesystem::remove_all(root_directory); }

    auto write_file(std::string const& contents) const -> void
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream{path} << contents;
    }

    auto read_file() const -> std::string
    {
        auto in = std::ifstream{path};
        return {std::istreambuf_iterator<char>{in}, {}};
    }
};

TEST_F(config_store_integration_test_t, load_returns_default_when_file_is_missing)
{
    EXPECT_EQ(sut.load().root, root_t{});
}

TEST_F(config_store_integration_test_t, load_does_not_create_file)
{
    static_cast<void>(sut.load());
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(config_store_integration_test_t, load_throws_when_file_is_malformed)
{
    write_file("dpi = ");
    EXPECT_THROW(static_cast<void>(sut.load()), serialization::parse_x);
}

TEST_F(config_store_integration_test_t, save_creates_directory_and_round_trips)
{
    auto root = root_t{};
    root.device.dpi.value(1600);

    sut.save(root);

    EXPECT_EQ(sut.load().root, root);
}

// a file where the directory belongs
TEST_F(config_store_integration_test_t, save_throws_io_x_when_directory_cannot_be_created)
{
    std::filesystem::create_directories(root_directory);
    std::ofstream{path.parent_path()} << "not a directory";

    EXPECT_THROW(sut.save(root_t{}), serialization::io_x);
}

// a symlink to itself cannot be checked, which is different from being missing
TEST_F(config_store_integration_test_t, load_throws_io_x_when_path_cannot_be_checked)
{
    std::filesystem::create_directories(path.parent_path());
    std::filesystem::create_symlink(path, path);

    EXPECT_THROW(static_cast<void>(sut.load()), serialization::io_x);
}

TEST_F(config_store_integration_test_t, load_or_create_returns_default_when_file_is_missing)
{
    EXPECT_EQ(sut.load_or_create().root, root_t{});
}

TEST_F(config_store_integration_test_t, load_or_create_writes_default_when_file_is_missing)
{
    static_cast<void>(sut.load_or_create());

    ASSERT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(sut.load().root, root_t{});
}

TEST_F(config_store_integration_test_t, load_or_create_loads_existing_file)
{
    write_file("[default_device]\ndpi = 1600\n");
    EXPECT_EQ(sut.load_or_create().root.device.dpi.value(), 1600);
}

// The comment, the unknown key, and the clamped value would all change if this wrote the file.
TEST_F(config_store_integration_test_t, load_or_create_leaves_existing_file_unchanged)
{
    auto const contents = std::string{"# comment\n[default_device]\nunknown = 1\nrotation = 5000.0\n"};
    write_file(contents);

    static_cast<void>(sut.load_or_create());

    EXPECT_EQ(read_file(), contents);
}

TEST_F(config_store_integration_test_t, load_or_create_leaves_malformed_file_unchanged)
{
    auto const contents = std::string{"dpi = "};
    write_file(contents);

    EXPECT_THROW(static_cast<void>(sut.load_or_create()), serialization::parse_x);

    EXPECT_EQ(read_file(), contents);
}

TEST_F(config_store_integration_test_t, saved_file_is_read_completely)
{
    sut.save(root_t{});
    EXPECT_THAT(sut.load().unread_settings, IsEmpty());
}

// a misspelled name, curves nested where they are not read, and a device that is not active
TEST_F(config_store_integration_test_t, load_finds_unread_settings)
{
    write_file("active_device = 'desk'\n"
               "[desk]\n"
               "dpi = 800\n"
               "rotaton = 3.0\n"
               "[default_profile.curves.configs.synchronous]\n"
               "gamma = 7.0\n"
               "[travel]\n"
               "dpi = 1600\n");

    using setting_t = serialization::tomlpp::unread_setting_t;
    EXPECT_THAT(sut.load().unread_settings,
        ElementsAre(Field(&setting_t::path, "desk.rotaton"), Field(&setting_t::path, "default_profile.curves.configs"),
            Field(&setting_t::path, "travel")));
}

} // namespace
} // namespace crv::model
