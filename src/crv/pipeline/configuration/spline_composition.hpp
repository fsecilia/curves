// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for production gain splines
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/spline/construction/spline/amr/spline_generator.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <concepts>

namespace crv::pipeline::configuration {

/// chooses the policy and the components that fit a production gain spline
///
/// The compiler and retained targets both fit splines with this, so the same target gives them the same spline.
class spline_composition_t
{
public:
    using policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;

private:
    using generator_factory_t = spline::spline_generator_factory_t<policy_t>;
    using spline_factory_t = spline::spline_factory_t<policy_t, generator_factory_t>;

public:
    using gain_fitter_t = construction::gain_fitter_t<policy_t, spline_factory_t>;

    static_assert(std::same_as<policy_t::target_policy_t, target_composition_t::policy_t>);
    static_assert(std::same_as<policy_t::spline_t, pipeline_t::gain_t>);

    static auto create_gain_fitter() -> gain_fitter_t
    {
        return {.build_spline = spline_factory_t{.create_generator = generator_factory_t{}}};
    }
};

} // namespace crv::pipeline::configuration
