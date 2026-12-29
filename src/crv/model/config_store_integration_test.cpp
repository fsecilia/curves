// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "config_store.hpp"
#include <crv/serialization/exceptions.hpp>
#include <crv/test/test.hpp>
#include <fstream>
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
    EXPECT_EQ(sut.load(), root_t{});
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

    EXPECT_EQ(sut.load(), root);
}

} // namespace
} // namespace crv::model
