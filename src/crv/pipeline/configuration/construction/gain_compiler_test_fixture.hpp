// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <utility>
#include <vector>

namespace crv::pipeline::configuration::construction::test {

// shares what the gain compiler isolation and integration fixtures have in common
struct gain_compiler_fixture_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using spline_result_t = std::expected<spline_report_t, spline::spline_construction_error_t<x_t>>;

    using admission_error_t = model::construction::curve_admission_error_t;
    using curve_error_t = model::authored_curve_error_t;
    using shaping_error_t = model::construction::common_output_error_t;

    // the level tells targets apart, so each stage can be seen to receive what the last one produced
    struct target_t
    {
        scalar_t level{};

        constexpr auto operator==(target_t const&) const noexcept -> bool = default;
    };

    struct mock_spline_factory_t
    {
        virtual ~mock_spline_factory_t() = default;
        MOCK_METHOD(spline_result_t, call, (pipeline_t::gain_t&, target_t, scalar_t, std::vector<x_t> const&), (const));
    };
    StrictMock<mock_spline_factory_t> mock_spline_factory;

    struct spline_factory_t
    {
        mock_spline_factory_t* mock;
        auto operator()(pipeline_t::gain_t& gain, target_t target, scalar_t tolerance, std::vector<x_t> points) const
            -> spline_result_t
        {
            return mock->call(gain, std::move(target), tolerance, points);
        }
    };

    template <typename target_builder_t>
    using compiler_t = gain_compiler_t<spline_policy_t, target_builder_t, spline_factory_t>;

    // describes one segment that the budget left above its tolerance
    static auto limited_report() -> spline_report_t
    {
        auto result = spline_report_t{.requested_tolerance = scalar_t{spline_policy_t::spline_gain_tolerance}};
        result.record(spline::interval_outcome_t::segment_budget_exhausted,
            {.left = x_t{1}, .right = x_t{2}, .metric_error = 0.5, .effective_tolerance = 0.25});
        return result;
    }

    model::curves_t curves;
    pipeline_t::gain_t gain{};
};

} // namespace crv::pipeline::configuration::construction::test
