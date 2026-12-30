// SPDX-License-Identifier: MIT

/// \file
/// \brief list of authored curve configs and curve names
///
/// This file is the source of truth of supported curves. Each curve has its own directory under crv/curves. To support
/// a new curve, add an entry for it to curve_id_t, add its config to curve_configs_t, and name it in the map. All 3 of
/// these must be in the same order. Its construction error joins authored_curve_error_t through its config. The ui does
/// not compile until authored_curve_message.cpp has messages for that error.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/log_normal/log_normal_config.hpp>
#include <crv/curves/saturating_ramp/saturating_ramp_config.hpp>
#include <crv/curves/smooth_gain/smooth_gain_config.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/sequential_enum_name_map.hpp>
#include <tuple>

namespace crv {
namespace model {

/// integer values to identify each curve
///
/// *** Order here must match curve_configs_t! ***
///
/// Serialization depends on these concrete values. This list is append-only; do not reorder.
enum class curve_id_t
{
    synchronous,
    log_normal,
    smooth_gain,
    saturating_ramp,
    count_
};

/// authored curve configs, ordered by id
///
/// Each config names the curve it authors through its curve_t<scalar_t> alias, so concrete curves are derived from this
/// list for whatever scalar the consumer needs.
///
/// *** Order here must match curve_id_t! ***
using curve_configs_t = std::tuple<curves::synchronous_config_t, curves::log_normal_config_t,
    curves::smooth_gain_config_t, curves::saturating_ramp_config_t>;
constexpr auto curves_count = static_cast<int_t>(std::tuple_size_v<curve_configs_t>);

} // namespace model

namespace reflection {

template <> struct enum_t<model::curve_id_t>
{
    static constexpr auto map
        = sequential_enum_name_map<model::curve_id_t>("synchronous", "log_normal", "smooth_gain", "saturating_ramp");
};

} // namespace reflection

namespace model {

// make sure all entries have the same number of entries; order can't be enforced programmatically
static_assert(curves_count == static_cast<std::size_t>(curve_id_t::count_));
static_assert(curves_count == reflection::enum_t<curve_id_t>::map.size());

} // namespace model
} // namespace crv
