// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview.hpp"
#include <crv/model/config.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::qt {
namespace {

struct previewed_target_test_t : Test
{
    using handle_t = previewed_target_t::handle_t;

    static auto create_handle() -> handle_t
    {
        return pipeline::configuration::retained_target_composition_t::create_builder()(model::curves_t{}).value();
    }
};

TEST_F(previewed_target_test_t, rejects_null)
{
    EXPECT_THAT([] { static_cast<void>(previewed_target_t{nullptr}); },
        ThrowsMessage<std::runtime_error>("a successful curve preview must have a target"));
}

TEST_F(previewed_target_test_t, shares_target)
{
    auto const handle = create_handle();
    EXPECT_EQ(&*previewed_target_t{handle}, handle.get());
}

TEST_F(previewed_target_test_t, is_not_null_after_being_moved_from)
{
    auto original = previewed_target_t{create_handle()};
    auto const* const expected = &*original;

    auto const moved = std::move(original);

    EXPECT_EQ(&*moved, expected);
    EXPECT_EQ(&*original, expected);
}

} // namespace
} // namespace crv::qt
