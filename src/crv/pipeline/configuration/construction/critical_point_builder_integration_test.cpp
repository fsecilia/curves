// SPDX-License-Identifier: MIT

/// \file
/// \brief admits closely spaced critical points with the production quadrature rule
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/math/abs.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/curves/synchronous.hpp>
#include <crv/model/shaping/construction/common_output_builder.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/model/shaping/domain_warp_curve.hpp>
#include <crv/model/shaping/input_affine_curve.hpp>
#include <crv/model/shaping/transforms/domain_warp.hpp>
#include <crv/model/shaping/transforms/input_affine.hpp>
#include <crv/model/shaping/transitions/smootherstep.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/test/test.hpp>
#include <algorithm>
#include <cmath>
#include <gmock/gmock.h>
#include <iterator>
#include <limits>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

struct critical_point_builder_integration_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using antiderivative_factory_t = quadrature::monotone_antiderivative_factory_t<scalar_t>;
    using rule_t = antiderivative_factory_t::default_rule_t;
    using sut_t = critical_point_builder_t<scalar_t, x_t, rule_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    struct points_only_curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    // returns the scalar this many representable steps above x
    static auto steps_above(scalar_t x, int_t count) -> scalar_t
    {
        for (; count > 0; --count) x = std::nextafter(x, std::numeric_limits<scalar_t>::max());
        return x;
    }

    auto admit(std::vector<scalar_t> points) const -> std::vector<scalar_t>
    {
        return sut(points_only_curve_t{std::move(points)}, domain_end).integration;
    }

    // checks every interval of the partition, including the first and last
    auto resolves_partition(std::vector<scalar_t> partition) const -> bool
    {
        partition.insert(partition.begin(), scalar_t{0});
        partition.push_back(domain_end);
        return std::ranges::adjacent_find(partition, [this](auto left, auto right) {
            return !sut.rule.resolves(left, right);
        }) == partition.end();
    }

    sut_t const sut{};
};

// --------------------------------------------------------------------------------------------------------------------
// points
// --------------------------------------------------------------------------------------------------------------------

struct close_points_case_t
{
    using scalar_t = critical_point_builder_integration_test_t::scalar_t;

    char const* name;
    std::vector<scalar_t> points;
    std::vector<scalar_t> admitted;
};

struct critical_point_builder_close_points_test_t : critical_point_builder_integration_test_t,
                                                    WithParamInterface<close_points_case_t>
{};

TEST_P(critical_point_builder_close_points_test_t, admits_resolvable_points)
{
    EXPECT_EQ(admit(GetParam().points), GetParam().admitted);
}

auto close_points_cases() -> std::vector<close_points_case_t>
{
    using fixture_t = critical_point_builder_integration_test_t;
    using limits_t = std::numeric_limits<fixture_t::scalar_t>;
    auto const above = [](fixture_t::scalar_t x, int_t count) { return fixture_t::steps_above(x, count); };
    auto const below_end = [](int_t log2_distance) {
        return fixture_t::domain_end - std::ldexp(fixture_t::scalar_t{1}, static_cast<int>(log2_distance));
    };

    return {
        {"one_step_apart", {0.2, above(0.2, 1)}, {0.2}},
        {"far_enough_apart", {0.2, above(0.2, 1000)}, {0.2, above(0.2, 1000)}},
        // representable steps shrink toward 0, so an absolute separation would discard these
        {"distinct_near_origin", {0x1p-200, 0x1p-199, 0x1.8p-199}, {0x1p-200, 0x1p-199, 0x1.8p-199}},
        {"smallest_positive", {limits_t::denorm_min(), 1.0}, {1.0}},
        {"last_step_before_domain_end", {1.0, below_end(-45)}, {1.0}},
        {"resolved_from_domain_end", {1.0, below_end(-30)}, {1.0, below_end(-30)}},
    };
}
INSTANTIATE_TEST_SUITE_P(points, critical_point_builder_close_points_test_t, ValuesIn(close_points_cases()),
    test_name_generator_t<close_points_case_t>{});

// Every neighbor in the chain is unresolved, but its ends are far apart.
struct critical_point_builder_chain_test_t : critical_point_builder_integration_test_t, WithParamInterface<float_t>
{
    auto SetUp() -> void override
    {
        for (auto step = int_t{0}; step < 1000; ++step) chain.push_back(steps_above(GetParam(), step));
    }

    std::vector<scalar_t> chain;
};

TEST_P(critical_point_builder_chain_test_t, resolves_every_interval)
{
    EXPECT_TRUE(resolves_partition(admit(chain)));
}

TEST_P(critical_point_builder_chain_test_t, does_not_merge_whole_chain)
{
    EXPECT_GT(admit(chain).size(), 1);
}

INSTANTIATE_TEST_SUITE_P(starts, critical_point_builder_chain_test_t, Values(1e-12, 0.2, 1.0, 200.0));

// --------------------------------------------------------------------------------------------------------------------
// omitted features
//
// The second of two unresolved points is a unit step, the hardest feature to leave out. No registered curve has one.
// Quadrature does not know that the point was omitted, so it must integrate the step or report that it did not
// converge.
// --------------------------------------------------------------------------------------------------------------------

struct omitted_step_case_t
{
    char const* name;
    int_t gap; // representable steps between the points
    bool refinement_limited;
};

struct critical_point_builder_omitted_step_test_t : critical_point_builder_integration_test_t,
                                                    WithParamInterface<omitted_step_case_t>
{
    using target_builder_t = spline::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;

    struct step_curve_t
    {
        using scalar_t = critical_point_builder_integration_test_t::scalar_t;

        scalar_t first;
        scalar_t step;

        auto operator()(scalar_t x) const -> scalar_t { return x < step ? scalar_t{1} : scalar_t{2}; }
        auto critical_points() const -> std::vector<scalar_t> { return {first, step}; }
    };

    static constexpr auto first = scalar_t{64};

    step_curve_t const curve{.first = first, .step = steps_above(first, GetParam().gap)};
    std::vector<scalar_t> const partition = sut(curve, domain_end).integration;
    target_builder_t const build_target{
        .build_antiderivative = {},
        .gain_tolerance = spline_policy_t::sensitivity_gain_tolerance,
        .first_query = spline_policy_t::sensitivity_first_query,
        .depth_limit = spline_policy_t::sensitivity_depth_limit,
    };
};

TEST_P(critical_point_builder_omitted_step_test_t, omits_step)
{
    EXPECT_EQ(partition, (std::vector<scalar_t>{first}));
}

TEST_P(critical_point_builder_omitted_step_test_t, integrates_step)
{
    auto const result = build_target(curve, domain_end, partition);
    auto const expected = scalar_t{2} - curve.step / domain_end;
    EXPECT_NEAR(result.target.gain(domain_end), expected, spline_policy_t::sensitivity_gain_tolerance);
}

TEST_P(critical_point_builder_omitted_step_test_t, reports_whether_refinement_converged)
{
    EXPECT_EQ(build_target(curve, domain_end, partition).refinement_limited, GetParam().refinement_limited);
}

omitted_step_case_t const omitted_step_cases[] = {
    {"adjacent", 1, false},
    {"unresolved_gap_contains_samples", 60, true},
};
INSTANTIATE_TEST_SUITE_P(steps, critical_point_builder_omitted_step_test_t, ValuesIn(omitted_step_cases),
    test_name_generator_t<omitted_step_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// composed curves
// --------------------------------------------------------------------------------------------------------------------

// Composes the offset, width, input scale, and sync speed below. On paper, the release ends exactly at the cusp:
// width/2 = sync_speed/scale. In binary64 the two land one step apart.
struct critical_point_builder_composed_curve_test_t : critical_point_builder_integration_test_t,
                                                      WithParamInterface<model::curve_interpretation_t>
{
    using interpretation_t = model::curve_interpretation_t;
    using synchronous_t = model::curves::synchronous_t;
    using evaluator_t = synchronous_t::evaluator_t<scalar_t>;
    using input_affine_t = shaping::transforms::input_affine_t<scalar_t>;
    using scaled_curve_t = shaping::input_affine_curve_t<input_affine_t, evaluator_t>;
    using warp_t = shaping::transforms::domain_warp_t<scalar_t, shaping::transitions::smootherstep_t>;
    using warped_curve_t = shaping::domain_warp_curve_t<warp_t, scaled_curve_t>;
    using common_output_builder_t = shaping::construction::common_output_builder_t<scalar_t>;

    static constexpr auto offset = scalar_t{0.1};
    static constexpr auto width = scalar_t{0.1};
    static constexpr auto scale = scalar_t{0.7};
    static constexpr auto sync_speed = scalar_t{0.035};

    static auto compose() -> warped_curve_t
    {
        auto config = synchronous_t::config_t{};
        config.sync_speed.value(sync_speed);
        return {warp_t::construct(offset, width, {}).value(),
            scaled_curve_t{
                input_affine_t::construct(scale, 0).value(), evaluator_t{model::curves::to_params<scalar_t>(config)}}};
    }

    // replaces the registered curve with the composed one
    struct composed_curve_builder_t
    {
        using error_t = common_output_builder_t::error_t;

        common_output_builder_t shape_curve{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};

        auto operator()(auto const&, model::common_curve_config_t const& config, scalar_t domain_end) const
        {
            return shape_curve(shaping::curve_evaluator_t{compose()}, config, domain_end);
        }
    };

    using sensitivity_target_builder_t = spline::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using spline_factory_t
        = spline::spline_factory_t<spline_policy_t, spline::spline_generator_factory_t<spline_policy_t>>;
    using gain_compiler_t = construction::gain_compiler_t<spline_policy_t, composed_curve_builder_t, sut_t,
        spline::gain_curve_target_builder_t, sensitivity_target_builder_t, spline_factory_t>;

    auto SetUp() -> void override { std::get<0>(curves.configs).interpretation.value(GetParam()); }

    // reports the authored gain, integrating a sensitivity over panels that shrink toward the shared point
    auto expected_gain(scalar_t x) const -> scalar_t
    {
        auto const curve = compose();
        if (GetParam() == interpretation_t::gain) return curve(x);

        static constexpr auto panel_count = int_t{50};
        auto const shared = offset + width;
        auto area = offset * curve(scalar_t{0});
        for (auto panel = int_t{0}; panel < panel_count; ++panel)
        {
            auto const near
                = panel + 1 == panel_count ? scalar_t{0} : std::ldexp(scalar_t{1}, -static_cast<int>(panel) - 1);
            auto const far = std::ldexp(scalar_t{1}, -static_cast<int>(panel));
            area += sut.rule.integrate(shared - far * width, shared - near * width, curve);
            area += sut.rule.integrate(shared + near * (x - shared), shared + far * (x - shared), curve);
        }
        return area / x;
    }

    gain_compiler_t const compile_gain{
        .shape_curve = {},
        .build_critical_points = {},
        .build_gain_target = {},
        .build_sensitivity_target = {
            .build_antiderivative = {},
            .gain_tolerance = spline_policy_t::sensitivity_gain_tolerance,
            .first_query = spline_policy_t::sensitivity_first_query,
            .depth_limit = spline_policy_t::sensitivity_depth_limit,
        },
        .build_spline = {.create_generator = {}},
    };

    model::curves_t curves;
    pipeline_t::gain_t gain{};
};

// verifies the geometry these tests depend on
TEST_P(critical_point_builder_composed_curve_test_t, authored_points_land_one_step_apart)
{
    auto points = compose().critical_points();
    std::ranges::sort(points);
    EXPECT_EQ(points, (std::vector<scalar_t>{offset, offset + width, steps_above(offset + width, 1)}));
}

TEST_P(critical_point_builder_composed_curve_test_t, fits_within_tolerance)
{
    auto const report = compile_gain(gain, curves);
    ASSERT_TRUE(report);
    EXPECT_EQ(report->counts.above_effective_tolerance(), 0);
}

TEST_P(critical_point_builder_composed_curve_test_t, follows_authored_gain)
{
    ASSERT_TRUE(compile_gain(gain, curves));

    auto hint = pipeline_t::gain_t::hint_t{};
    auto max_error = scalar_t{};
    for (auto const x : {scalar_t{0.201}, scalar_t{0.21}, scalar_t{0.3}, scalar_t{1.0}, scalar_t{10.0}})
    {
        auto const actual = from_fixed<scalar_t>(gain.evaluate(to_fixed<x_t>(x), hint));
        max_error = std::max(max_error, abs(actual - expected_gain(x)));
    }
    EXPECT_LE(max_error, scalar_t{1.05} * spline_policy_t::spline_gain_tolerance);
}

INSTANTIATE_TEST_SUITE_P(interpretations, critical_point_builder_composed_curve_test_t,
    Values(model::curve_interpretation_t::gain, model::curve_interpretation_t::sensitivity));

} // namespace
} // namespace crv::pipeline::configuration::construction
