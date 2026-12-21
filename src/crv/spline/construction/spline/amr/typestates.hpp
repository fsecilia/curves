// SPDX-License-Identifier: MIT

/// \file
/// \brief compile-time state encoding
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <utility>

namespace crv::spline {

/// encodes workspace runtime state in its compile-time type
template <typename t_workspace_t, typename t_report_t> struct typestates_t
{
    using workspace_t = t_workspace_t;
    using report_t = t_report_t;

    /// refined intervals, and the report that describes them
    ///
    /// The state owns the report and only refers to the workspace, so a reused workspace holds nothing from an earlier
    /// report.
    struct unassembled_t
    {
        using report_t = typestates_t::report_t;

        workspace_t& workspace;
        report_t report;

        explicit unassembled_t(workspace_t& w, report_t r) : workspace{w}, report{std::move(r)} {}
        unassembled_t(unassembled_t const&) = delete;
        unassembled_t& operator=(unassembled_t const&) = delete;
        unassembled_t(unassembled_t&&) = default;
        unassembled_t& operator=(unassembled_t&&) = default;
    };

    struct unrefined_t
    {
        workspace_t& workspace;
        using next_t = unassembled_t;

        explicit unrefined_t(workspace_t& w) : workspace{w} {}
        unrefined_t(unrefined_t const&) = delete;
        unrefined_t& operator=(unrefined_t const&) = delete;
        unrefined_t(unrefined_t&&) = default;
        unrefined_t& operator=(unrefined_t&&) = default;
    };

    struct unseeded_t
    {
        workspace_t& workspace;
        using next_t = unrefined_t;

        explicit unseeded_t(workspace_t& w) : workspace{w} {}
        unseeded_t(unseeded_t const&) = delete;
        unseeded_t& operator=(unseeded_t const&) = delete;
        unseeded_t(unseeded_t&&) = default;
        unseeded_t& operator=(unseeded_t&&) = default;
    };

    using initial_t = unseeded_t;
};

} // namespace crv::spline
