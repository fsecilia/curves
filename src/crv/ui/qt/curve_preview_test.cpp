// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_preview.hpp"
#include <crv/model/config.hpp>
#include <crv/test/test.hpp>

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

//
// death tests
//

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

struct previewed_target_death_test_t : previewed_target_test_t
{};

TEST_F(previewed_target_death_test_t, null_asserts)
{
    EXPECT_DEBUG_DEATH(static_cast<void>(previewed_target_t{nullptr}), "target must not be null");
}

#endif

} // namespace
} // namespace crv::qt
