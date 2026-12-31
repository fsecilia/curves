// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_fitting.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <gmock/gmock.h>
#include <optional>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

struct gain_fitting_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = spline_policy_t::spline_t;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using spline_error_t = spline::spline_construction_error_t<x_t>;
    using spline_result_t = std::expected<spline_report_t, spline_error_t>;
    using quality_report_t = gain_quality_report_t<spline_report_t>;
    using result_t = std::expected<quality_report_t, spline_error_t>;
    using integration_report_t = model::construction::integration_report_t<scalar_t>;

    // cannot be copied or moved, so fitting can only borrow it
    struct target_t
    {
        target_t() = default;
        target_t(target_t const&) = delete;
    };
    using interpreted_target_t = model::construction::interpreted_target_t<target_t, scalar_t>;

    struct mock_spline_factory_t
    {
        virtual ~mock_spline_factory_t() = default;
        MOCK_METHOD(spline_result_t, call, (gain_t&, target_t const&, scalar_t, std::vector<x_t> const&), (const));
    };
    StrictMock<mock_spline_factory_t> mock_spline_factory;

    // accepts whatever it is given, so that only the caller decides how the target is passed
    struct spline_factory_t
    {
        mock_spline_factory_t* mock;

        template <typename arg_t>
        auto operator()(gain_t& gain, arg_t&& target, scalar_t tolerance, std::vector<x_t> points) const
            -> spline_result_t
        {
            static_assert(std::same_as<arg_t, target_t const&>);
            return mock->call(gain, target, tolerance, points);
        }
    };
    spline_factory_t const build_spline{&mock_spline_factory};

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto tolerance = scalar_t{spline_policy_t::spline_gain_tolerance};

    spline_report_t const report{.requested_tolerance = 0.25};
    gain_t gain{};

    auto fit(interpreted_target_t const& interpreted) -> result_t
    {
        return fit_gain<spline_policy_t>(build_spline, gain, interpreted);
    }
};

// 0.1 is not on the fixed grid, and the smallest scalar rounds onto the origin, where the spline already has a knot
TEST_F(gain_fitting_test_t, borrows_target_and_rounds_its_critical_points)
{
    auto const interpreted = interpreted_target_t{.target = {},
        .domain_end = domain_end,
        .critical_points = {std::numeric_limits<scalar_t>::denorm_min(), 0.1, 2}};
    auto const knots = std::vector<x_t>{to_fixed<x_t>(0.1), x_t{2}};
    EXPECT_CALL(mock_spline_factory, call(Ref(gain), Ref(interpreted.target), tolerance, knots))
        .WillOnce(Return(report));

    EXPECT_EQ(fit(interpreted), (result_t{quality_report_t{.spline = report}}));
}

TEST_F(gain_fitting_test_t, same_target_can_be_fitted_again)
{
    auto const interpreted = interpreted_target_t{.target = {}, .domain_end = domain_end, .critical_points = {2}};
    auto const knots = std::vector<x_t>{x_t{2}};
    EXPECT_CALL(mock_spline_factory, call(Ref(gain), Ref(interpreted.target), tolerance, knots))
        .WillOnce(Return(report))
        .WillOnce(Return(report));

    auto const first = fit(interpreted);

    EXPECT_EQ(fit(interpreted), first);
}

TEST_F(gain_fitting_test_t, settled_integration_has_nothing_to_report)
{
    auto const interpreted = interpreted_target_t{.target = {},
        .domain_end = domain_end,
        .critical_points = {},
        .integration = integration_report_t{.achieved_error = 0.5, .max_error = 0.25}};
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(report));

    EXPECT_EQ(fit(interpreted), (result_t{quality_report_t{.spline = report}}));
}

TEST_F(gain_fitting_test_t, limited_integration_is_reported_with_the_spline)
{
    auto const integration_error = quality_report_t::integration_error_t{.error = 3, .coordinate = 2};
    auto const interpreted = interpreted_target_t{.target = {},
        .domain_end = domain_end,
        .critical_points = {},
        .integration = integration_report_t{.achieved_error = 0.5,
            .max_error = 0.25,
            .refinement_limited = true,
            .limited_gain_error = integration_error}};
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(report));

    EXPECT_EQ(fit(interpreted), (result_t{quality_report_t{.spline = report, .integration_error = integration_error}}));
}

TEST_F(gain_fitting_test_t, spline_failure_is_returned)
{
    auto const error = spline_error_t{
        .reason = spline::spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(std::unexpected{error}));

    EXPECT_EQ(fit({.target = {}, .domain_end = domain_end, .critical_points = {}}), (result_t{std::unexpected{error}}));
}

TEST_F(gain_fitting_test_t, thrown_diagnostic_propagates)
{
    using residual_error_t = spline::residual_error_t<scalar_t, x_t>;
    auto const error = residual_error_t{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1},
        .value = -0.5,
    };
    EXPECT_CALL(mock_spline_factory, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(fit({.target = {}, .domain_end = domain_end, .critical_points = {}})); },
        throws_diagnostic<residual_error_t>(error));
}

} // namespace
} // namespace crv::pipeline::configuration::construction
