// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "test_app.hpp"
#include <crv/test/test.hpp>

namespace crv {

/// owns the app until the tests finish
struct test_app_t::environment_t : Environment
{
    std::unique_ptr<test_app_t> app;

    auto TearDown() -> void override { app.reset(); }
};

// gtest owns the environment
test_app_t::environment_t* const test_app_t::environment_
    = static_cast<environment_t*>(AddGlobalTestEnvironment(new environment_t));

auto test_app_t::instance() -> test_app_t const&
{
    auto& app = environment_->app;
    if (!app) app.reset(new test_app_t);
    return *app;
}

} // namespace crv
