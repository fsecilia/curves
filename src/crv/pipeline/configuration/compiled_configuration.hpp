// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/pipeline/configuration/runtime.hpp>

namespace crv::pipeline::configuration {

/// product of a successful compilation
///
/// This type is hosted. Only the runtime configuration may be sent to the kernel; the quality report stays in
/// userspace, for the caller to present.
template <typename t_quality_report_t> struct compiled_configuration_t
{
    using quality_report_t = t_quality_report_t;

    runtime_t runtime; // validated
    quality_report_t quality;
};

} // namespace crv::pipeline::configuration
