// SPDX-License-Identifier: MIT

/// \file
/// \brief admits closely spaced critical points with the production quadrature rule
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/curves/domain.hpp>
#include <crv/curves/synchronous/synchronous.hpp>
#include <crv/curves/synchronous/synchronous_config.hpp>
#include <crv/math/abs.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/model/authored_curve.hpp>
#include <crv/model/construction/authored_curve_builder.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/common_output_builder.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/pipeline/configuration/construction/gain_fitter.hpp>
#include <crv/quadrature/monotone_antiderivative_factory.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/shaping/domain_warp_curve.hpp>
#include <crv/shaping/input_affine_curve.hpp>
#include <crv/shaping/transforms/domain_warp.hpp>
#include <crv/shaping/transforms/input_affine.hpp>
#include <crv/spline/construction/spline_partition.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/target/curve_target.hpp>
#include <crv/test/test.hpp>
#include <crv/transitions/smootherstep.hpp>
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
    using sut_t = model::construction::critical_point_builder_t<scalar_t, rule_t>;
    using sensitivity_target_builder_t = target::monotone_sensitivity_curve_target_builder_t<antiderivative_factory_t>;
    using spline_factory_t
        = spline::spline_factory_t<spline_policy_t, spline::spline_generator_factory_t<spline_policy_t>>;
    using common_input_builder_t = model::construction::common_input_builder_t<scalar_t>;
    using common_output_builder_t = model::construction::common_output_builder_t<scalar_t>;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    struct points_only_curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    // replaces the configured curve with an injected one
    template <typename curve_t> struct injected_curve_builder_t
    {
        using error_t = common_output_builder_t::error_t;

        curve_t curve;
        common_output_builder_t shape_curve{.negative_output_tolerance = spline_policy_t::spline_gain_tolerance};

        auto operator()(auto const&, model::common_curve_config_t const& config, scalar_t domain_end) const
        {
            return shape_curve(shaping::curve_evaluator_t{curve}, config, domain_end);
        }
    };

    template <typename curve_t>
    using curve_builder_t
        = model::construction::authored_curve_builder_t<scalar_t, model::construction::curve_admitter_t,
            model::authored_curve_factory_t<scalar_t>, common_input_builder_t, injected_curve_builder_t<curve_t>>;

    template <typename curve_t>
    using gain_compiler_t = construction::gain_compiler_t<spline_policy_t,
        model::construction::interpreted_target_builder_t<scalar_t, curve_builder_t<curve_t>, sut_t,
            target::gain_curve_target_builder_t, sensitivity_target_builder_t>,
        gain_fitter_t<spline_policy_t, spline_factory_t>>;

    static auto make_sensitivity_target_builder() -> sensitivity_target_builder_t
    {
        return {
            .build_antiderivative = {},
            .gain_tolerance = spline_policy_t::target_policy_t::sensitivity_gain_tolerance,
            .first_query = spline_policy_t::target_policy_t::sensitivity_first_query,
            .depth_limit = spline_policy_t::target_policy_t::sensitivity_depth_limit,
        };
    }

    // compiles an injected curve with the production stages that follow it
    template <typename curve_t>
    auto compile(curve_t curve, curves::curve_interpretation_t interpretation) -> gain_compiler_t<curve_t>::result_t
    {
        auto const compile_gain = gain_compiler_t<curve_t>{
            .build_target = {
                .build_curve = {
                    .admit_curves = {},
                    .create_curve = {},
                    .shape_input = {},
                    .shape_curve = {.curve = std::move(curve)},
                },
                .build_critical_points = {},
                .build_gain_target = {},
                .build_sensitivity_target = make_sensitivity_target_builder(),
            },
            .fit_gain = {.build_spline = {.create_generator = {}}},
        };
        auto curves = model::curves_t{};
        std::get<0>(curves.configs).interpretation.value(interpretation);
        return compile_gain(gain, curves);
    }

    // returns the largest difference between the compiled gain and the expected one
    auto max_gain_error(std::vector<scalar_t> const& inputs, auto const& expected_gain) const -> scalar_t
    {
        auto hint = pipeline_t::gain_t::hint_t{};
        auto result = scalar_t{};
        for (auto const x : inputs)
        {
            auto const actual = from_fixed<scalar_t>(gain.evaluate(to_fixed<x_t>(x), hint));
            result = std::max(result, abs(actual - expected_gain(x)));
        }
        return result;
    }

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
    pipeline_t::gain_t gain{};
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
    // representable steps just below the domain end are 2^-45 wide
    auto const below_end
        = [](int_t count) { return fixture_t::domain_end - static_cast<fixture_t::scalar_t>(count) * 0x1p-45; };

    return {
        {"one_step_apart", {0.2, above(0.2, 1)}, {0.2}},
        {"three_coincident", {0.2, 0.2, 0.2}, {0.2}},
        {"three_one_step_apart", {above(0.2, 1), 0.2, above(0.2, 2)}, {0.2}},
        {"far_enough_apart", {0.2, above(0.2, 1000)}, {0.2, above(0.2, 1000)}},
        // representable steps shrink toward 0, so an absolute separation would discard these
        {"distinct_near_origin", {0x1p-200, 0x1p-199, 0x1.8p-199}, {0x1p-200, 0x1p-199, 0x1.8p-199}},
        {"smallest_positive", {limits_t::denorm_min(), 1.0}, {1.0}},
        {"last_step_before_domain_end", {1.0, below_end(1)}, {1.0}},
        {"last_three_steps_before_domain_end", {below_end(1), 1.0, below_end(3), below_end(2)}, {1.0}},
        {"resolved_from_domain_end", {1.0, below_end(0x8000)}, {1.0, below_end(0x8000)}},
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
// One point after the first in an unresolved cluster is a unit step, the hardest feature to leave out. Quadrature does
// not know that the point was omitted, so it must integrate the step or report that it did not converge.
// --------------------------------------------------------------------------------------------------------------------

struct omitted_step_case_t
{
    char const* name;
    std::vector<int_t> offsets; // representable steps from the first point to each of the others
    int_t step_offset;
    bool refinement_limited;
};

struct critical_point_builder_omitted_step_test_t : critical_point_builder_integration_test_t,
                                                    WithParamInterface<omitted_step_case_t>
{
    struct step_curve_t
    {
        using scalar_t = critical_point_builder_integration_test_t::scalar_t;

        std::vector<scalar_t> points;
        scalar_t step;

        auto operator()(scalar_t x) const -> scalar_t { return x < step ? scalar_t{1} : scalar_t{2}; }
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };

    static constexpr auto first = scalar_t{64};

    static auto make_points() -> std::vector<scalar_t>
    {
        auto result = std::vector<scalar_t>{first};
        for (auto const offset : GetParam().offsets) result.push_back(steps_above(first, offset));
        return result;
    }

    step_curve_t const curve{.points = make_points(), .step = steps_above(first, GetParam().step_offset)};
    std::vector<scalar_t> const partition = sut(curve, domain_end).integration;
    sensitivity_target_builder_t const build_target = make_sensitivity_target_builder();
};

TEST_P(critical_point_builder_omitted_step_test_t, omits_step)
{
    EXPECT_EQ(partition, (std::vector<scalar_t>{first}));
}

TEST_P(critical_point_builder_omitted_step_test_t, integrates_step)
{
    auto const result = build_target(curve, domain_end, partition);
    auto const expected = scalar_t{2} - curve.step / domain_end;
    EXPECT_NEAR(result.target.gain(domain_end), expected, spline_policy_t::target_policy_t::sensitivity_gain_tolerance);
}

TEST_P(critical_point_builder_omitted_step_test_t, reports_whether_refinement_converged)
{
    EXPECT_EQ(build_target(curve, domain_end, partition).refinement_limited, GetParam().refinement_limited);
}

omitted_step_case_t const omitted_step_cases[] = {
    {"adjacent", {1}, 1, false},
    {"unresolved_gap_contains_samples", {60}, 60, true},
    {"second_of_three_adjacent", {1, 2}, 1, false},
    {"third_of_three_adjacent", {1, 2}, 2, true},
    {"second_of_three_spread", {30, 60}, 30, true},
    {"third_of_three_spread", {30, 60}, 60, true},
};
INSTANTIATE_TEST_SUITE_P(steps, critical_point_builder_omitted_step_test_t, ValuesIn(omitted_step_cases),
    test_name_generator_t<omitted_step_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// composed curves
// --------------------------------------------------------------------------------------------------------------------

// Composes the offset, width, input scale, and sync speed below. On paper, the release ends exactly at the cusp:
// width/2 = sync_speed/scale. In binary64 the two land one step apart.
struct critical_point_builder_composed_curve_test_t : critical_point_builder_integration_test_t,
                                                      WithParamInterface<curves::curve_interpretation_t>
{
    using interpretation_t = curves::curve_interpretation_t;
    using synchronous_t = curves::synchronous_t<scalar_t>;
    using input_affine_t = shaping::transforms::input_affine_t<scalar_t>;
    using scaled_curve_t = shaping::input_affine_curve_t<input_affine_t, synchronous_t>;
    using warp_t = shaping::transforms::domain_warp_t<scalar_t, transitions::smootherstep_t>;
    using warped_curve_t = shaping::domain_warp_curve_t<warp_t, scaled_curve_t>;

    static constexpr auto offset = scalar_t{0.1};
    static constexpr auto width = scalar_t{0.1};
    static constexpr auto scale = scalar_t{0.7};
    static constexpr auto sync_speed = scalar_t{0.035};

    static auto compose() -> warped_curve_t
    {
        auto config = curves::synchronous_config_t{};
        config.sync_speed.value(sync_speed);
        return {warp_t::construct(offset, width, {}).value(),
            scaled_curve_t{input_affine_t::construct(scale, 0).value(),
                synchronous_t::construct(curves::to_params<scalar_t>(config)).value()}};
    }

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
};

// verifies the geometry these tests depend on, whatever other points the curve reports
TEST_P(critical_point_builder_composed_curve_test_t, release_end_and_cusp_land_one_step_apart)
{
    auto const release_end = offset + width;
    EXPECT_THAT(compose().critical_points(), IsSupersetOf({release_end, steps_above(release_end, 1)}));
}

TEST_P(critical_point_builder_composed_curve_test_t, fits_within_tolerance)
{
    auto const report = compile(compose(), GetParam());
    ASSERT_TRUE(report);
    EXPECT_EQ(report->spline.counts.above_effective_tolerance(), 0);
}

TEST_P(critical_point_builder_composed_curve_test_t, follows_authored_gain)
{
    ASSERT_TRUE(compile(compose(), GetParam()));

    auto const error = max_gain_error({0.201, 0.21, 0.3, 1.0, 10.0}, [this](scalar_t x) { return expected_gain(x); });
    EXPECT_LE(error, scalar_t{1.05} * spline_policy_t::spline_gain_tolerance);
}

INSTANTIATE_TEST_SUITE_P(interpretations, critical_point_builder_composed_curve_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

// --------------------------------------------------------------------------------------------------------------------
// clusters
//
// An input scale moves all of a curve's critical points together, and an offset decides how finely scalars can tell
// them apart. These tests shrink one curve until its 3 points are a few representable steps apart, and then until they
// coincide. The whole rise of the curve shrinks with them, so it ends as a step.
// --------------------------------------------------------------------------------------------------------------------

struct cluster_case_t
{
    using scalar_t = critical_point_builder_integration_test_t::scalar_t;

    char const* name;
    scalar_t offset;
    scalar_t scale;
    int_t integration_count;
    int_t spline_count;
    bool settles; // quadrature has enough representable coordinates to resolve the rise
};

struct critical_point_builder_cluster_test_t : critical_point_builder_integration_test_t,
                                               WithParamInterface<cluster_case_t>
{
    using interpretation_t = curves::curve_interpretation_t;

    // ramp with a hard clamp at each end, which reports both corners and the unit crossing between them
    struct clamped_ramp_t
    {
        using scalar_t = critical_point_builder_integration_test_t::scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        static constexpr auto low = scalar_t{0.5};
        static constexpr auto high = scalar_t{2};
        static constexpr auto crossing = scalar_t{5};
        static constexpr auto low_corner = low * crossing;
        static constexpr auto high_corner = high * crossing;

        auto operator()(scalar_t x) const -> scalar_t { return std::clamp(x / crossing, low, high); }
        auto operator()(jet_t x) const -> jet_t
        {
            auto const is_rising = low_corner <= primal(x) && primal(x) < high_corner;
            return {(*this)(primal(x)), is_rising ? tangent(x) / crossing : scalar_t{0}};
        }

        // integral from 0 to a nonnegative x
        static auto area(scalar_t x) -> scalar_t
        {
            auto const rising = std::clamp(x, low_corner, high_corner);
            return low * std::min(x, low_corner) + (rising * rising - low_corner * low_corner) / (2 * crossing)
                + high * std::max(x - high_corner, scalar_t{0});
        }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return curves::input_domain_t<scalar_t>::full();
        }
        auto critical_points() const -> std::vector<scalar_t> { return {crossing, low_corner, high_corner}; }
    };

    using input_affine_t = shaping::transforms::input_affine_t<scalar_t>;
    using curve_t = shaping::input_affine_curve_t<input_affine_t, clamped_ramp_t>;

    static auto expected_gain(interpretation_t interpretation, scalar_t x) -> scalar_t
    {
        auto const offset = GetParam().offset;
        auto const scale = GetParam().scale;
        auto const released = std::max(scale * (x - offset), scalar_t{0});
        if (interpretation == interpretation_t::gain) return clamped_ramp_t{}(released);
        return (clamped_ramp_t::low * std::min(x, offset) + clamped_ramp_t::area(released) / scale) / x;
    }

    // No spline can follow a step, so this only samples at least 1/2 away from a cluster that has become one.
    auto expect_authored_gain(interpretation_t interpretation) -> void
    {
        ASSERT_TRUE(compile(curve, interpretation));

        auto const error = max_gain_error({50.0, 99.5, 103.0, 107.0, 112.0, 200.0, 255.0},
            [interpretation](scalar_t x) { return expected_gain(interpretation, x); });
        EXPECT_LE(error, scalar_t{1.05} * spline_policy_t::spline_gain_tolerance);
    }

    curve_t const curve{input_affine_t::construct(GetParam().scale, GetParam().offset).value(), clamped_ramp_t{}};
};

// verifies that no point was lost before the builder saw it
TEST_P(critical_point_builder_cluster_test_t, curve_reports_every_point)
{
    EXPECT_EQ(std::ssize(curve.critical_points()), 3);
}

TEST_P(critical_point_builder_cluster_test_t, integration_keeps_resolvable_points)
{
    EXPECT_EQ(std::ssize(sut(curve, domain_end).integration), GetParam().integration_count);
}

TEST_P(critical_point_builder_cluster_test_t, integration_resolves_every_interval)
{
    EXPECT_TRUE(resolves_partition(sut(curve, domain_end).integration));
}

TEST_P(critical_point_builder_cluster_test_t, spline_keeps_distinct_points)
{
    EXPECT_EQ(std::ssize(spline::create_spline_partition<x_t>(sut(curve, domain_end).all, domain_end)),
        GetParam().spline_count);
}

TEST_P(critical_point_builder_cluster_test_t, gain_follows_curve)
{
    expect_authored_gain(interpretation_t::gain);
}

TEST_P(critical_point_builder_cluster_test_t, sensitivity_follows_curve)
{
    expect_authored_gain(interpretation_t::sensitivity);
}

// If the rise spans only a few representable steps, quadrature runs out of coordinates before it settles. What it could
// not resolve is then too narrow to affect the gain, so there is nothing to warn about.
TEST_P(critical_point_builder_cluster_test_t, sensitivity_reports_unsettled_integration_without_excess)
{
    auto const report = compile(curve, interpretation_t::sensitivity);

    ASSERT_TRUE(report);
    EXPECT_EQ(report->integration_error.has_value(), !GetParam().settles);
    EXPECT_EQ(report->integration_warning(), std::nullopt);
}

cluster_case_t const cluster_cases[] = {
    {"apart", 100.0, 1.0, 3, 3, true},
    {"within_minimum_segment_width", 100.0, 0x1p20, 3, 3, true},
    {"few_steps_apart", 100.0, 0x1p36, 3, 3, false},
    {"partly_resolved", 100.0, 0x1p41, 2, 3, false},
    {"unresolved", 100.0, 0x1p44, 1, 3, false},
    {"coincident", 100.0, 0x1p60, 1, 1, true},
    {"below_first_fixed_coordinate", 0.0, 0x1p60, 3, 0, true},
    {"coincident_one_step_below_domain_end", 0x1.fffffffffffffp7, 0x1p60, 0, 1, true},
};
INSTANTIATE_TEST_SUITE_P(
    clusters, critical_point_builder_cluster_test_t, ValuesIn(cluster_cases), test_name_generator_t<cluster_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// unreported features
// --------------------------------------------------------------------------------------------------------------------

struct critical_point_builder_unreported_steps_test_t : critical_point_builder_integration_test_t
{
    // rises by 1 in many equal steps without reporting any of them
    struct staircase_t
    {
        using scalar_t = critical_point_builder_integration_test_t::scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        static constexpr auto step_count = scalar_t{200};

        auto operator()(scalar_t x) const -> scalar_t
        {
            return 1 + std::floor(x * step_count / domain_end) / step_count;
        }
        auto operator()(jet_t x) const -> jet_t { return {(*this)(primal(x)), scalar_t{0}}; }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return curves::input_domain_t<scalar_t>::full();
        }
        auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };
};

// Quadrature has to search for each step, and reaches its limit on work before it has found them all. The error left
// over is large enough to matter, so it must be reported.
TEST_F(critical_point_builder_unreported_steps_test_t, sensitivity_compiles_and_reports_integration_warning)
{
    auto const report = compile(staircase_t{}, curves::curve_interpretation_t::sensitivity);

    ASSERT_TRUE(report);
    EXPECT_TRUE(report->integration_warning());
}

// --------------------------------------------------------------------------------------------------------------------
// low corners
//
// A small power of x changes by as much over each octave, all the way down. If it is clamped from below, its corner can
// land at any distance from 0, however small. The slow rise just above a corner before the first query still needs the
// extra depth that quadrature allows there.
// --------------------------------------------------------------------------------------------------------------------

struct low_corner_case_t
{
    using scalar_t = critical_point_builder_integration_test_t::scalar_t;

    char const* name;
    scalar_t corner;
    scalar_t power;
    bool settles; // the extra depth is enough to resolve the curve just above the corner
};

struct critical_point_builder_low_corner_test_t : critical_point_builder_integration_test_t,
                                                  WithParamInterface<low_corner_case_t>
{
    // power of x that is held below its corner
    struct clamped_power_t
    {
        using scalar_t = critical_point_builder_integration_test_t::scalar_t;
        using jet_t = crv::jet_t<scalar_t>;

        scalar_t corner;
        scalar_t power;

        auto operator()(scalar_t x) const -> scalar_t { return std::pow(std::max(x, corner), power); }
        auto operator()(jet_t x) const -> jet_t
        {
            auto const f = (*this)(primal(x));
            return {f, primal(x) < corner ? scalar_t{0} : power * f / primal(x) * tangent(x)};
        }

        // average from 0 to an x at or above the corner
        auto mean(scalar_t x) const -> scalar_t
        {
            auto const held = corner / x * std::pow(corner, power);
            return (std::pow(x, power) + power * held) / (power + 1);
        }

        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return curves::input_domain_t<scalar_t>::full();
        }
        auto critical_points() const -> std::vector<scalar_t> { return {corner}; }
    };

    clamped_power_t const curve{.corner = GetParam().corner, .power = GetParam().power};
};

// If the corner is out of reach even with the extra depth, what is left is too narrow to affect the gain.
TEST_P(critical_point_builder_low_corner_test_t, sensitivity_reports_unsettled_integration_without_excess)
{
    auto const report = compile(curve, curves::curve_interpretation_t::sensitivity);

    ASSERT_TRUE(report);
    EXPECT_EQ(report->integration_error.has_value(), !GetParam().settles);
    EXPECT_EQ(report->integration_warning(), std::nullopt);
}

TEST_P(critical_point_builder_low_corner_test_t, sensitivity_follows_curve)
{
    ASSERT_TRUE(compile(curve, curves::curve_interpretation_t::sensitivity));

    auto const error = max_gain_error(
        {0x1p-44, 0x1p-40, 0x1p-20, 1e-3, 1.0, 100.0, 255.0}, [this](scalar_t x) { return curve.mean(x); });
    EXPECT_LE(error, scalar_t{1.05} * spline_policy_t::spline_gain_tolerance);
}

low_corner_case_t const low_corner_cases[] = {
    {"far_below_first_query", 5e-30, 0.01, true},
    {"near_smallest_scalar", 5e-300, 0.02, false},
    {"below_first_query", 1e-20, 0.01, true},
    {"just_above_first_query", 4.91e-16, 0.011, true},
    {"above_first_query", 5e-15, 0.2, true},
};
INSTANTIATE_TEST_SUITE_P(corners, critical_point_builder_low_corner_test_t, ValuesIn(low_corner_cases),
    test_name_generator_t<low_corner_case_t>{});

} // namespace
} // namespace crv::pipeline::configuration::construction
