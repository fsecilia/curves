// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_construction_measurement.hpp"
#include <crv/model/curves.hpp>
#include <crv/pipeline/configuration/compiler.hpp>
#include <crv/tuple.hpp>

namespace crv::performance {

auto verify_production_graph() -> void
{
    using curve_factory_t = model::authored_curve_factory_t<float_t>;
    using graph_t = construction_graph_t<curve_factory_t>;

    auto recorder = graph_t::recorder_t{steady_clock_t{}};
    auto const compile = graph_t::create_compiler(curve_factory_t{}, graph_t::spline_factory_t{}, recorder);
    auto const compile_production = pipeline::configuration::compiler_t{};

    auto device = model::device_t{};
    device.dpi.value(1000);

    for (auto index = int_t{0}; index < model::curves_count; ++index)
    {
        for (auto const interpretation : {interpretation_t::gain, interpretation_t::sensitivity})
        {
            auto profile = model::profile_t{};
            profile.curves.active.value(static_cast<model::curve_id_t>(index));
            tuple::visit_at(profile.curves.configs, static_cast<std::size_t>(index),
                [&](auto& config) { config.interpretation.value(interpretation); });

            auto gain = pipeline_t::gain_t{};
            auto const quality = compile(gain, profile.curves);
            auto const production = compile_production(device, profile);
            if (!quality || !production || !(gain == production->runtime.gain) || *quality != production->quality)
            {
                throw std::runtime_error{std::format(
                    "benchmark graph does not match the production compiler for registered curve {}", index)};
            }
        }
    }
}

} // namespace crv::performance
