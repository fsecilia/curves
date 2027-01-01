// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <QApplication>
#include <memory>
#include <string>

namespace crv {

/// lazily created singleton app used during testing
///
/// The app is destroyed when the tests finish, not during static destruction. A Qt Quick Controls plugin that a test
/// loads has static data that the app still uses, and that data is destroyed before any static that was created
/// earlier.
class test_app_t
{
public:
    test_app_t(test_app_t const&) = delete;
    auto operator=(test_app_t const&) -> test_app_t& = delete;

    static auto instance() -> test_app_t const&;

private:
    struct environment_t;
    static environment_t* const environment_;

    test_app_t() = default;

    int argc = 1;
    std::string name = "gtest_runner";
    std::array<char*, 2> argv{name.data(), nullptr};
    std::unique_ptr<QApplication> app{std::make_unique<QApplication>(argc, argv.data())};
};

} // namespace crv
