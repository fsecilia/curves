// SPDX-License-Identifier: GPL-2.0+ OR MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>

namespace crv::pipeline::configuration {

/// commits a validated configuration candidate into live pipeline storage
struct committer_t
{
    template <typename target_t, typename validated_candidate_t>
    constexpr auto operator()(target_t& target, validated_candidate_t const& validated) const noexcept -> void
    {
        auto const& candidate = validated.candidate;
        target.commit_configuration([&](auto& config, auto& gain, auto& state, auto& mode) noexcept {
            config = candidate.config;
            gain = candidate.gain;
            state = {};
            mode = target_t::mode_t::active;
        });
    }
};

} // namespace crv::pipeline::configuration
