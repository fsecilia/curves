// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "default_target_policy.hpp"

namespace crv::target {
namespace {

using sut_t = default_target_policy_t<float_t>;

// quadrature rejects any other values when it runs
static_assert(sut_t::domain_end > 0);
static_assert(sut_t::sensitivity_gain_tolerance > sut_t::scalar_t{0});
static_assert(sut_t::sensitivity_depth_limit >= 0);
static_assert(sut_t::scalar_t{0} < sut_t::sensitivity_first_query);
static_assert(sut_t::sensitivity_first_query < sut_t::scalar_t{sut_t::domain_end});

} // namespace
} // namespace crv::target
