// SPDX-License-Identifier: MIT

/// \file
/// \brief list of authored curve configs and curve names
///
/// This file is the source of truth of supported curves. When adding a new curve, add an entry for it to curve_id_t,
/// add its config to curve_configs_t, and name it in the map. All 3 of these must be in the same order. Then add its
/// construction error to authored_curve_error_t, where the order does not matter.
///
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/curves/log_normal_config.hpp>
#include <crv/model/curves/saturating_ramp_config.hpp>
#include <crv/model/curves/smooth_gain_config.hpp>
#include <crv/model/curves/synchronous_config.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/sequential_enum_name_map.hpp>
#include <tuple>

namespace crv {
namespace model::curves {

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
using curve_configs_t
    = std::tuple<synchronous_config_t, log_normal_config_t, smooth_gain_config_t, saturating_ramp_config_t>;
constexpr auto curves_count = static_cast<int_t>(std::tuple_size_v<curve_configs_t>);

} // namespace model::curves

namespace reflection {

template <> struct enum_t<model::curves::curve_id_t>
{
    static constexpr auto map = sequential_enum_name_map<model::curves::curve_id_t>(
        "synchronous", "log_normal", "smooth_gain", "saturating_ramp");
};

} // namespace reflection

namespace model::curves {

// make sure all entries have the same number of entries; order can't be enforced programmatically
static_assert(curves_count == static_cast<std::size_t>(curve_id_t::count_));
static_assert(curves_count == reflection::enum_t<curve_id_t>::map.size());

} // namespace model::curves
} // namespace crv
