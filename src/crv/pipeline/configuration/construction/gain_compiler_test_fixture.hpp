// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/model/shaping/construction/common_output_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <utility>
#include <vector>

namespace crv::pipeline::configuration::construction::test {

// shares the external dependencies of the gain compiler isolation and integration fixtures
struct gain_compiler_fixture_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using points_builder_t = critical_point_builder_t<scalar_t, x_t, quadrature::rules::gauss_kronrod_t<scalar_t>>;
    using critical_points_t = points_builder_t::result_t;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using spline_result_t = std::expected<spline_report_t, spline::spline_construction_error_t<x_t>>;
    using shaping_error_t = shaping::construction::common_output_error_t;

    struct shaped_curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };
    using shaping_result_t = std::expected<shaped_curve_t, shaping_error_t>;

    struct target_t
    {};

    struct target_result_t
    {
        target_t target;
        std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error{};
    };

    struct mock_shaped_curve_builder_t
    {
        virtual ~mock_shaped_curve_builder_t() = default;
        MOCK_METHOD(shaping_result_t, call, (model::common_curve_config_t const&, scalar_t), (const));
    };
    StrictMock<mock_shaped_curve_builder_t> mock_shaped_curve_builder;

    struct shaped_curve_builder_t
    {
        using error_t = shaping_error_t;
        mock_shaped_curve_builder_t* mock;

        template <typename evaluator_t>
        auto operator()(shaping::curve_evaluator_t<evaluator_t>, model::common_curve_config_t const& common,
            scalar_t domain_end) const -> shaping_result_t
        {
            return mock->call(common, domain_end);
        }
    };

    struct mock_gain_target_builder_t
    {
        virtual ~mock_gain_target_builder_t() = default;
        MOCK_METHOD(target_t, call, (shaped_curve_t), (const));
    };
    StrictMock<mock_gain_target_builder_t> mock_gain_target_builder;

    struct gain_target_builder_t
    {
        mock_gain_target_builder_t* mock;
        auto operator()(shaped_curve_t curve) const -> target_t { return mock->call(std::move(curve)); }
    };

    struct mock_sensitivity_target_builder_t
    {
        virtual ~mock_sensitivity_target_builder_t() = default;
        MOCK_METHOD(target_result_t, call, (shaped_curve_t, scalar_t, std::vector<scalar_t> const&), (const));
    };
    StrictMock<mock_sensitivity_target_builder_t> mock_sensitivity_target_builder;

    struct sensitivity_target_builder_t
    {
        mock_sensitivity_target_builder_t* mock;
        auto operator()(shaped_curve_t curve, scalar_t domain_end, std::vector<scalar_t> const& points) const
            -> target_result_t
        {
            return mock->call(std::move(curve), domain_end, points);
        }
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

    template <typename builder_t>
    using compiler_t = gain_compiler_t<spline_policy_t, shaped_curve_builder_t, builder_t, gain_target_builder_t,
        sensitivity_target_builder_t, spline_factory_t>;

    template <typename builder_t> auto make_compiler(builder_t builder) -> compiler_t<builder_t>
    {
        return {{&mock_shaped_curve_builder}, std::move(builder), {&mock_gain_target_builder},
            {&mock_sensitivity_target_builder}, {&mock_spline_factory}};
    }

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
