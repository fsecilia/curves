// SPDX-License-Identifier: MIT

/// \file
/// \brief deterministic cases for the curve construction benchmark
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/test/performance/curve_construction_measurement.hpp>
#include <functional>
#include <string>
#include <vector>

namespace crv::performance {

/// says how much of a case an authored config can already describe
enum class case_wiring_t : uint8_t
{
    production, // created from a registered config by the production curve factory
    injected, // created by the benchmark, because the curve or its shaping is not wired into production
};

struct construction_case_t
{
    std::string name; // family/label
    std::string parameters;
    case_wiring_t wiring;
    std::function<case_report_t(interpretation_t, measurement_settings_t const&)> measure;
};

/// creates every case, grouped by family
///
/// \throws std::runtime_error if a registered case uses a value outside its authored range
auto create_construction_corpus() -> std::vector<construction_case_t>;

} // namespace crv::performance
