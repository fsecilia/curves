// SPDX-License-Identifier: MIT

/// \file
/// \brief selects concrete transitions from the configured transition inventory
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/shaping/transitions/continuity.hpp>
#include <crv/model/shaping/transitions/nast.hpp>
#include <crv/model/shaping/transitions/smootherstep.hpp>
#include <crv/model/shaping/transitions/smootheststep.hpp>
#include <crv/model/shaping/transitions/smoothstep.hpp>
#include <cassert>
#include <utility>

namespace crv::shaping::transitions {

/// passes the transition for a given continuity to a continuation
struct transition_factory_t
{
    template <typename continuation_t>
    [[nodiscard]] auto operator()(continuity_t continuity, continuation_t&& continuation) const -> decltype(auto)
    {
        switch (continuity)
        {
            case continuity_t::c1: return std::forward<continuation_t>(continuation)(smoothstep_t{});
            case continuity_t::c2: return std::forward<continuation_t>(continuation)(smootherstep_t{});
            case continuity_t::c3: return std::forward<continuation_t>(continuation)(smootheststep_t{});
            case continuity_t::cinfinity: return std::forward<continuation_t>(continuation)(nast_t{});
        }

        assert(false && "transition_factory_t: continuity out of range");
        std::unreachable();
    }
};

} // namespace crv::shaping::transitions
