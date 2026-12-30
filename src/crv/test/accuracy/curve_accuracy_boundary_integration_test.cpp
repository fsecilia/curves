// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_accuracy_boundary.hpp"
#include <crv/curves/domain.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/test/accuracy/accuracy_test_runner.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace crv::accuracy {
namespace {

struct curve_accuracy_boundary_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using fixed_t = crv::fixed_t<int64_t, 16>;
    using x_t = spline::prod_pipeline_config_t::x_t;
    using range_t = sweep_range_t<fixed_t>;
    using metrics_t = error_metrics_t<error_metrics_policy_t<fixed_t, scalar_t, fixed_t>>;
    using reason_t = shaping::curve_evaluation_error_t;
    using diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(scalar_t, evaluate, (scalar_t), (const));
        MOCK_METHOD(jet_t, evaluate, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        mock_curve_t* mock;
        auto operator()(scalar_t x) const -> scalar_t { return mock->evaluate(x); }
        auto operator()(jet_t x) const -> jet_t { return mock->evaluate(x); }
    };
    curve_t const curve{&mock_curve};

    struct mock_approximation_t
    {
        virtual ~mock_approximation_t() = default;
        MOCK_METHOD(fixed_t, evaluate, (fixed_t), (const));
    };
    StrictMock<mock_approximation_t> mock_approximation;

    struct approximation_t
    {
        mock_approximation_t* mock;
        auto operator()(fixed_t x) const -> fixed_t { return mock->evaluate(x); }
    };

    struct foreign_error_t
    {
        int_t payload;
    };

    std::ostringstream output;
    std::ostringstream diagnostics;
    curve_accuracy_boundary_t<scalar_t, x_t> boundary{diagnostics};
    range_t const range{fixed_t{1}, fixed_t{4}, fixed_t{1}};

    static auto evaluation_failure(reason_t reason, scalar_t coordinate) -> diagnostic_t
    {
        return {
            .reason = reason,
            .operation = shaping::curve_evaluation_operation_t::evaluation,
            .coordinate = coordinate,
        };
    }

    auto expect_sample(int_t x, int_t gain) -> void
    {
        EXPECT_CALL(mock_curve, evaluate(static_cast<scalar_t>(x))).WillOnce(Return(static_cast<scalar_t>(gain)));
        EXPECT_CALL(mock_approximation, evaluate(fixed_t{x})).WillOnce(Return(fixed_t{gain}));
    }

    // drives the real gain target and sweep runner through the executable's operation boundary
    auto sweep(bool fuzzed = false) -> void
    {
        auto const target = spline::gain_curve_target_t{curve};
        auto const reference = [&target](scalar_t x) { return target.gain(x); };
        auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
            approximation_t{&mock_approximation}, reference, output};
        if (fuzzed) runner.run_fuzzed(range, range.step);
        else runner.run_uniform(range);
    }

    auto run() -> int
    {
        return boundary([this] {
            sweep();
            return EXIT_SUCCESS;
        });
    }
};

TEST_F(curve_accuracy_boundary_integration_test_t, completed_sweep_reports_metrics)
{
    InSequence sequence;
    expect_sample(1, 2);
    expect_sample(2, 3);
    expect_sample(3, 5);

    EXPECT_EQ(run(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3\nmin = 0"));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_integration_test_t, initial_reference_failure_aborts_without_metrics)
{
    EXPECT_CALL(mock_curve, evaluate(scalar_t{1})).WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::nan, 1)});

    EXPECT_EQ(run(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: nan; sample input 1\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));
}

TEST_F(curve_accuracy_boundary_integration_test_t, partial_sweep_does_not_report_metrics_and_can_retry)
{
    InSequence sequence;
    expect_sample(1, 2);
    EXPECT_CALL(mock_curve, evaluate(scalar_t{2}))
        .WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::negative_finite_result, 2)});
    expect_sample(1, 2);
    expect_sample(2, 3);
    expect_sample(3, 5);

    EXPECT_EQ(run(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: negative_finite_result; sample input 2\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));

    output.str("");
    diagnostics.str("");
    EXPECT_EQ(run(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3"));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_integration_test_t, completed_sweep_remains_but_later_failure_stops_the_run)
{
    InSequence sequence;
    expect_sample(1, 2);
    expect_sample(2, 3);
    expect_sample(3, 5);
    EXPECT_CALL(mock_curve, evaluate(scalar_t{1}))
        .WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::negative_infinity, 1)});

    auto const status = boundary([this] {
        sweep();
        sweep();
        sweep();
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    auto const text = output.str();
    auto const first = text.find("diff:");
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(text.find("diff:", first + 1), std::string::npos);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: negative_infinity; sample input 1\n");
}

TEST_F(curve_accuracy_boundary_integration_test_t, fuzzed_reference_failure_aborts_without_metrics)
{
    InSequence sequence;
    expect_sample(1, 2);
    EXPECT_CALL(mock_curve, evaluate(scalar_t{2})).WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::nan, 2)});

    auto const status = boundary([this] {
        sweep(true);
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: nan; sample input 2\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));
}

TEST_F(curve_accuracy_boundary_integration_test_t, construction_jet_failure_preserves_its_reason_and_coordinate)
{
    using policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;
    auto const midpoint = static_cast<scalar_t>(policy_t::domain_end) / scalar_t{2};
    InSequence sequence;
    EXPECT_CALL(mock_curve, evaluate(scalar_t{0})).WillOnce(Return(scalar_t{1}));
    EXPECT_CALL(mock_curve, evaluate(jet_t{midpoint, 1.0}))
        .WillOnce(throw_diagnostic_t{evaluation_failure(reason_t::nonfinite_derivative, midpoint)});

    auto const status = boundary([this] {
        auto const target = spline::gain_curve_target_t{curve};
        auto approximation = policy_t::spline_t{};
        auto const construction = factory_t{}(approximation, target, policy_t::spline_gain_tolerance);
        if (!construction) return report_construction_failure(diagnostics, construction.error());
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: nonfinite_derivative; sample input 128\n");
    EXPECT_TRUE(output.str().empty());
}

// Follows the executable's construction step with a gain that no cubic segment reproduces, at a tolerance that needs
// more segments than the budget allows. Construction succeeds, so the run continues, but the shortfall is reported.
TEST_F(curve_accuracy_boundary_integration_test_t, limited_construction_is_reported_without_failing_the_run)
{
    struct curved_target_t
    {
        auto gain(scalar_t x) const noexcept -> scalar_t { return 2 + std::pow(x / 256, 3); }
        auto transfer(jet_t x) const noexcept -> jet_t
        {
            return {x.f * gain(x.f), (2 + 4 * std::pow(x.f / 256, 3)) * x.df};
        }
    };
    using policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;

    auto const status = boundary([this] {
        auto approximation = policy_t::spline_t{};
        auto const construction = factory_t{}(approximation, curved_target_t{}, scalar_t{1e-12});
        if (!construction) return report_construction_failure(diagnostics, construction.error());
        report_refinement(diagnostics, *construction);
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_SUCCESS);
    EXPECT_THAT(diagnostics.str(), HasSubstr("\nWarning: "));
}

// the evaluator itself detects this failure, unlike the thrown failures above
TEST_F(curve_accuracy_boundary_integration_test_t, real_evaluator_detects_invalid_sample_and_next_run_completes)
{
    struct evaluator_t
    {
        using scalar_t = curve_accuracy_boundary_integration_test_t::scalar_t;

        scalar_t const* defect;

        auto operator()(scalar_t x) const -> scalar_t { return x == scalar_t{2} ? *defect : x; }
        auto operator()(jet_t x) const -> jet_t { return {(*this)(primal(x)), tangent(x)}; }
        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return {0.0, 4.0}; }
        auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };
    auto defect = std::numeric_limits<scalar_t>::quiet_NaN();
    auto const target = spline::gain_curve_target_t{shaping::curve_evaluator_t{evaluator_t{&defect}}};
    auto const reference = [&target](scalar_t x) { return target.gain(x); };
    auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
        approximation_t{&mock_approximation}, reference, output};
    auto const run_sweep = [&] {
        return boundary([&] {
            runner.run_uniform(range);
            return EXIT_SUCCESS;
        });
    };
    EXPECT_CALL(mock_approximation, evaluate(_)).WillRepeatedly(ReturnArg<0>());

    EXPECT_EQ(run_sweep(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: nan; sample input 2\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));

    defect = 2.0;
    diagnostics.str("");
    EXPECT_EQ(run_sweep(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3\nmin = 0"));
    EXPECT_TRUE(diagnostics.str().empty());
}

// The evaluator allows positive infinity, because a limiter could still use it. The accuracy executable has no limiter,
// so its gain target must stop the sweep.
TEST_F(curve_accuracy_boundary_integration_test_t, real_gain_target_detects_overflowed_gain_and_next_run_completes)
{
    struct evaluator_t
    {
        using scalar_t = curve_accuracy_boundary_integration_test_t::scalar_t;

        scalar_t const* defect;

        auto operator()(scalar_t x) const -> scalar_t { return x == scalar_t{2} ? *defect : x; }
        auto operator()(jet_t x) const -> jet_t { return {(*this)(primal(x)), tangent(x)}; }
        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t> { return {0.0, 4.0}; }
        auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };
    auto defect = std::numeric_limits<scalar_t>::infinity();
    auto const target = spline::gain_curve_target_t{shaping::curve_evaluator_t{evaluator_t{&defect}}};
    auto const reference = [&target](scalar_t x) { return target.gain(x); };
    auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
        approximation_t{&mock_approximation}, reference, output};
    auto const run_sweeps = [&] {
        return boundary([&] {
            runner.run_uniform(range);
            runner.run_uniform(range);
            return EXIT_SUCCESS;
        });
    };
    EXPECT_CALL(mock_approximation, evaluate(_)).WillRepeatedly(ReturnArg<0>());

    EXPECT_EQ(run_sweeps(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: curve target gain primal_not_finite; input 2\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));

    defect = 2.0;
    diagnostics.str("");
    EXPECT_EQ(run_sweeps(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3\nmin = 0"));
    EXPECT_TRUE(diagnostics.str().empty());
}

// The curve results are finite, so only the target's product rule can fail. The executable builds its spline this way
// before any sweep.
TEST_F(curve_accuracy_boundary_integration_test_t, construction_transfer_overflow_aborts_before_any_sweep)
{
    using policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;
    auto const midpoint = static_cast<scalar_t>(policy_t::domain_end) / scalar_t{2};
    InSequence sequence;
    EXPECT_CALL(mock_curve, evaluate(scalar_t{0})).WillOnce(Return(scalar_t{1}));
    EXPECT_CALL(mock_curve, evaluate(jet_t{midpoint, 1.0}))
        .WillOnce(Return(jet_t{1.0, std::numeric_limits<scalar_t>::max()}));

    auto const status = boundary([this] {
        auto const target = spline::gain_curve_target_t{curve};
        auto approximation = policy_t::spline_t{};
        auto const construction = factory_t{}(approximation, target, policy_t::spline_gain_tolerance);
        if (!construction) return report_construction_failure(diagnostics, construction.error());
        sweep();
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Curve accuracy run aborted: curve target transfer jet tangent_not_finite; input 128\n");
    EXPECT_TRUE(output.str().empty());
}

// The transfer is finite at every sample, so only the real interval factory can report this. Sampling the gain at the
// right endpoint is the last thing construction does before it stops.
TEST_F(curve_accuracy_boundary_integration_test_t, construction_polynomial_overflow_aborts_before_any_sweep)
{
    using policy_t = spline::default_spline_policy_t<scalar_t, spline::prod_pipeline_config_t>;
    using factory_t = spline::spline_factory_t<policy_t, spline::spline_generator_factory_t<policy_t>>;
    auto const end = static_cast<scalar_t>(policy_t::domain_end);
    auto const gain = std::numeric_limits<scalar_t>::max() / (scalar_t{2} * end);
    InSequence sequence;
    EXPECT_CALL(mock_curve, evaluate(scalar_t{0})).WillOnce(Return(gain));
    EXPECT_CALL(mock_curve, evaluate(jet_t{end / scalar_t{2}, 1.0})).WillOnce(Return(jet_t{gain, 0.0}));
    EXPECT_CALL(mock_curve, evaluate(jet_t{end, 1.0})).WillOnce(Return(jet_t{gain, 0.0}));

    auto const status = boundary([this] {
        auto const target = spline::gain_curve_target_t{curve};
        auto approximation = policy_t::spline_t{};
        auto const construction = factory_t{}(approximation, target, policy_t::spline_gain_tolerance);
        if (!construction) return report_construction_failure(diagnostics, construction.error());
        sweep();
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: segment polynomial normalized_coefficient_not_finite; degree 2; "
        "interval [0 (0), 1152921504606846976 (256)]\n");
    EXPECT_TRUE(output.str().empty());
}

// The real rule detects this failure in a residual mean. No accuracy executable integrates a sensitivity curve yet, so
// this covers the boundary and sweep runner rather than a shipped tool.
TEST_F(curve_accuracy_boundary_integration_test_t, real_quadrature_detects_invalid_residual_and_next_run_completes)
{
    struct integrand_t
    {
        scalar_t const* defect;

        auto operator()(scalar_t x) const -> scalar_t { return x == scalar_t{1} ? *defect : scalar_t{2}; }
    };
    auto defect = scalar_t{2};
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const target = build_target(integrand_t{&defect}, scalar_t{4}).target;
    auto const reference = [&target](scalar_t x) { return target.gain(x); };
    auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
        approximation_t{&mock_approximation}, reference, output};
    auto const run_sweeps = [&] {
        return boundary([&] {
            runner.run_uniform(range);
            runner.run_uniform(range);
            return EXIT_SUCCESS;
        });
    };
    EXPECT_CALL(mock_approximation, evaluate(_)).WillRepeatedly(Return(fixed_t{2}));

    defect = std::numeric_limits<scalar_t>::quiet_NaN();
    EXPECT_EQ(run_sweeps(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: quadrature average result_not_finite; interval [0, 2]\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));

    defect = 2.0;
    diagnostics.str("");
    EXPECT_EQ(run_sweeps(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3"));
    EXPECT_TRUE(diagnostics.str().empty());
}

// The rule accepts every interval, but adding the children's areas overflows while the target is being built. This also
// covers the boundary rather than a shipped tool.
TEST_F(curve_accuracy_boundary_integration_test_t, real_refinement_detects_overflow_and_next_run_completes)
{
    struct integrand_t
    {
        scalar_t base;
        scalar_t spike;

        // samples at 1 reach only the left child of [0, 4]
        auto operator()(scalar_t x) const -> scalar_t { return x == scalar_t{1} ? spike : base; }
    };
    constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const run_build = [&](integrand_t integrand) {
        return boundary([&] {
            output << build_target(integrand, scalar_t{4}).target.gain(scalar_t{4});
            return EXIT_SUCCESS;
        });
    };

    EXPECT_EQ(run_build({.base = 0.225 * max_value, .spike = 0.95 * max_value}), EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Curve accuracy run aborted: adaptive quadrature area_sum_not_finite; interval [0, 4]\n");
    EXPECT_TRUE(output.str().empty());

    diagnostics.str("");
    EXPECT_EQ(run_build({.base = 2.0, .spike = 2.0}), EXIT_SUCCESS);
    EXPECT_EQ(output.str(), "2");
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_integration_test_t, real_refinement_reports_unsplittable_interval)
{
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const knots = std::array{scalar_t{3}, std::nextafter(scalar_t{3}, scalar_t{4})};

    auto const status = boundary([&] {
        static_cast<void>(build_target([](scalar_t x) { return x; }, scalar_t{4}, knots));
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: adaptive quadrature no_interior_midpoint; interval [3, 3.0000000000000004]\n");
}

TEST_F(curve_accuracy_boundary_integration_test_t, real_refinement_reports_unresolved_interval)
{
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const right = std::nextafter(std::nextafter(scalar_t{3}, scalar_t{4}), scalar_t{4});
    auto const knots = std::array{scalar_t{3}, right};

    auto const status = boundary([&] {
        static_cast<void>(build_target([](scalar_t x) { return x; }, scalar_t{4}, knots));
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted: adaptive quadrature unresolved_parent_geometry; interval [3, "
        "3.0000000000000009]\n");
}

// The rule and refinement accept every segment, but the running total overflows at the last one.
TEST_F(curve_accuracy_boundary_integration_test_t, real_cache_detects_overflowing_total_and_next_run_completes)
{
    constexpr auto max_value = std::numeric_limits<scalar_t>::max();
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const run_build = [&](scalar_t height) {
        return boundary([&] {
            auto const knots = std::array{scalar_t{1}, scalar_t{2}, scalar_t{3}};
            output << build_target([=](scalar_t) { return height; }, scalar_t{4}, knots).target.gain(scalar_t{4});
            return EXIT_SUCCESS;
        });
    };

    EXPECT_EQ(run_build(0.3 * max_value), EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Curve accuracy run aborted: antiderivative cache area_total_not_finite; segment [3, 4]\n");
    EXPECT_TRUE(output.str().empty());

    diagnostics.str("");
    EXPECT_EQ(run_build(2.0), EXIT_SUCCESS);
    EXPECT_EQ(output.str(), "2");
    EXPECT_TRUE(diagnostics.str().empty());
}

// No rule samples the origin, so the retained antiderivative finds this defect while the sweep is running.
TEST_F(curve_accuracy_boundary_integration_test_t, real_antiderivative_detects_invalid_mean_and_next_run_completes)
{
    auto defect = std::numeric_limits<scalar_t>::infinity();
    auto const build_target
        = spline::sensitivity_curve_target_builder_t<quadrature::antiderivative_factory_t<scalar_t>>{
            .build_antiderivative = {}, .gain_tolerance = 1e-10, .depth_limit = 8};
    auto const target
        = build_target([&](scalar_t x) { return x == scalar_t{0} ? defect : scalar_t{2}; }, scalar_t{4}).target;
    auto const reference = [&target](scalar_t x) { return target.gain(x); };
    auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
        approximation_t{&mock_approximation}, reference, output};
    auto const run_sweep = [&] {
        return boundary([&] {
            runner.run_uniform(range_t{fixed_t{0}, fixed_t{3}, fixed_t{1}});
            return EXIT_SUCCESS;
        });
    };
    EXPECT_CALL(mock_approximation, evaluate(_)).WillRepeatedly(Return(fixed_t{2}));

    EXPECT_EQ(run_sweep(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted: antiderivative mean integrand_not_finite; input 0\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));

    defect = 2.0;
    diagnostics.str("");
    EXPECT_EQ(run_sweep(), EXIT_SUCCESS);
    EXPECT_THAT(output.str(), HasSubstr("diff:\nsample count = 3"));
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_integration_test_t, unrelated_reference_exception_is_not_translated)
{
    EXPECT_CALL(mock_curve, evaluate(scalar_t{1})).WillOnce(Throw(foreign_error_t{17}));

    try
    {
        run();
        FAIL() << "expected original exception";
    }
    catch (foreign_error_t const& error)
    {
        EXPECT_EQ(error.payload, 17);
    }
    EXPECT_TRUE(diagnostics.str().empty());
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));
}

} // namespace
} // namespace crv::accuracy
