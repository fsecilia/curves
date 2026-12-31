// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/curves/curve_interpretation.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/overloaded.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/quadrature/rules.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace crv::pipeline::configuration::construction::test {

// shares the external dependencies of the gain compiler isolation and integration fixtures
struct gain_compiler_fixture_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using points_builder_t
        = model::construction::critical_point_builder_t<scalar_t, x_t, quadrature::rules::gauss_kronrod_t<scalar_t>>;
    using critical_points_t = points_builder_t::result_t;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using spline_result_t = std::expected<spline_report_t, spline::spline_construction_error_t<x_t>>;
    using interpretation_t = curves::curve_interpretation_t;

    using admission_error_t = model::construction::curve_admission_error_t;
    using curve_error_t = model::authored_curve_error_t;
    using shaping_error_t = model::construction::common_output_error_t;

    struct curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    // what the curve builder passes to the compiler, by whichever continuation it chooses
    struct built_curve_t
    {
        curve_t curve;
        interpretation_t interpretation;
    };
    using curve_builder_result_t = std::variant<built_curve_t, admission_error_t, curve_error_t, shaping_error_t>;

    struct mock_curve_builder_t
    {
        virtual ~mock_curve_builder_t() = default;
        MOCK_METHOD(curve_builder_result_t, call, (model::curves_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_curve_builder_t> mock_curve_builder;

    // passes the mock's result to the continuation for its type
    struct curve_builder_t
    {
        using admission_error_t = gain_compiler_fixture_t::admission_error_t;
        using curve_error_t = gain_compiler_fixture_t::curve_error_t;
        using shaping_error_t = gain_compiler_fixture_t::shaping_error_t;
        mock_curve_builder_t* mock;

        auto operator()(model::curves_t const& curves, scalar_t domain_end, auto&& consume, auto&& fail) const
        {
            return std::visit(
                overloaded_t{
                    [&](built_curve_t built) { return consume(std::move(built.curve), built.interpretation); },
                    [&](auto error) { return fail(std::move(error)); },
                },
                mock->call(curves, domain_end));
        }
    };

    struct target_t
    {};

    struct target_result_t
    {
        target_t target;
        std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error{};
    };

    struct mock_gain_target_builder_t
    {
        virtual ~mock_gain_target_builder_t() = default;
        MOCK_METHOD(target_t, call, (curve_t), (const));
    };
    StrictMock<mock_gain_target_builder_t> mock_gain_target_builder;

    struct gain_target_builder_t
    {
        mock_gain_target_builder_t* mock;
        auto operator()(curve_t curve) const -> target_t { return mock->call(std::move(curve)); }
    };

    struct mock_sensitivity_target_builder_t
    {
        virtual ~mock_sensitivity_target_builder_t() = default;
        MOCK_METHOD(target_result_t, call, (curve_t, scalar_t, std::vector<scalar_t> const&), (const));
    };
    StrictMock<mock_sensitivity_target_builder_t> mock_sensitivity_target_builder;

    struct sensitivity_target_builder_t
    {
        mock_sensitivity_target_builder_t* mock;
        auto operator()(curve_t curve, scalar_t domain_end, std::vector<scalar_t> const& points) const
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
    using compiler_t = gain_compiler_t<spline_policy_t, curve_builder_t, builder_t, gain_target_builder_t,
        sensitivity_target_builder_t, spline_factory_t>;

    template <typename builder_t> auto make_compiler(builder_t builder) -> compiler_t<builder_t>
    {
        return {{&mock_curve_builder}, std::move(builder), {&mock_gain_target_builder},
            {&mock_sensitivity_target_builder}, {&mock_spline_factory}};
    }

    // describes a successfully built curve with the interpretation under test
    auto built_curve(std::vector<scalar_t> points = {}) const -> curve_builder_result_t
    {
        return built_curve_t{.curve = {.points = std::move(points)}, .interpretation = interpretation};
    }

    // describes one segment that the budget left above its tolerance
    static auto limited_report() -> spline_report_t
    {
        auto result = spline_report_t{.requested_tolerance = scalar_t{spline_policy_t::spline_gain_tolerance}};
        result.record(spline::interval_outcome_t::segment_budget_exhausted,
            {.left = x_t{1}, .right = x_t{2}, .metric_error = 0.5, .effective_tolerance = 0.25});
        return result;
    }

    interpretation_t interpretation = interpretation_t::sensitivity;
    model::curves_t curves;
    pipeline_t::gain_t gain{};
};

} // namespace crv::pipeline::configuration::construction::test
