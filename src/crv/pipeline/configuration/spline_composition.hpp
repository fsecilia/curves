// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for production gain splines
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <concepts>

namespace crv::pipeline::configuration {

/// chooses the policy and the factory that fit a production gain spline
///
/// The compiler and retained targets both fit splines with this, so the same target gives them the same spline.
class spline_composition_t
{
public:
    using policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;

    static_assert(std::same_as<policy_t::target_policy_t, target_composition_t::policy_t>);
    static_assert(std::same_as<policy_t::spline_t, pipeline_t::gain_t>);

    static auto create_factory() -> factory_t
    {
        return {.create_generator = spline::spline_generator_factory_t<policy_t>{}};
    }
};

} // namespace crv::pipeline::configuration
