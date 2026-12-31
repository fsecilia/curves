// SPDX-License-Identifier: MIT

/// \file
/// \brief composition root for retained production targets
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/construction/retained_target_builder.hpp>
#include <crv/pipeline/configuration/retained_target.hpp>
#include <crv/pipeline/configuration/spline_composition.hpp>
#include <crv/pipeline/configuration/target_composition.hpp>
#include <crv/target/trace_sampler.hpp>

namespace crv::pipeline::configuration {

/// chooses the components that build and keep a production target
///
/// The target comes from the same composition root that the compiler uses, and so does the spline. A retained target is
/// therefore the function that the compiler would fit, and compiling it gives the same gain.
class retained_target_composition_t
{
public:
    using spline_policy_t = spline_composition_t::policy_t;
    using scalar_t = spline_policy_t::scalar_t;
    using retained_target_t = configuration::retained_target_t<spline_policy_t>;
    using builder_t = construction::retained_target_builder_t<spline_policy_t, target_composition_t::builder_t,
        target::trace_sampler_t<scalar_t>, spline_composition_t::gain_fitter_t>;

    static auto create_builder() -> builder_t
    {
        return {
            .build_target = target_composition_t::create_builder(),
            .sample = target::trace_sampler_t<scalar_t>{},
            .fit_gain = spline_composition_t::create_gain_fitter(),
        };
    }
};

} // namespace crv::pipeline::configuration
