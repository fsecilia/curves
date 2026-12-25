// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "factory.hpp"
#include <crv/test/test.hpp>
#include <concepts>

namespace crv::shaping::transitions {
namespace {

struct transition_factory_test_t : Test
{
    transition_factory_t sut{};

    template <typename expected_t> auto selects(continuity_t continuity) const -> bool
    {
        return sut(continuity,
            []<typename transition_t>(transition_t) -> bool { return std::same_as<transition_t, expected_t>; });
    }
};

TEST_F(transition_factory_test_t, c1_selects_smoothstep)
{
    EXPECT_TRUE(selects<smoothstep_t>(continuity_t::c1));
}

TEST_F(transition_factory_test_t, c2_selects_smootherstep)
{
    EXPECT_TRUE(selects<smootherstep_t>(continuity_t::c2));
}

TEST_F(transition_factory_test_t, c3_selects_smootheststep)
{
    EXPECT_TRUE(selects<smootheststep_t>(continuity_t::c3));
}

TEST_F(transition_factory_test_t, cinfinity_selects_nast)
{
    EXPECT_TRUE(selects<nast_t>(continuity_t::cinfinity));
}

} // namespace
} // namespace crv::shaping::transitions
