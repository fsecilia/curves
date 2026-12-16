// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_accuracy_boundary.hpp"
#include <crv/spline/construction/curve_target.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/spline/spline_factory.hpp>
#include <crv/test/accuracy/accuracy_test_runner.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <sstream>
#include <string>

namespace crv::accuracy {
namespace {

struct curve_accuracy_boundary_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using fixed_t = crv::fixed_t<int64_t, 16>;
    using range_t = sweep_range_t<fixed_t>;
    using metrics_t = error_metrics_t<error_metrics_policy_t<fixed_t, scalar_t, fixed_t>>;
    using context_t = curve_accuracy_context_t<scalar_t>;
    using reason_t = shaping::curve_evaluation_error_t;
    using exception_t = shaping::curve_evaluation_exception_t;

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
    curve_accuracy_boundary_t<scalar_t> boundary{diagnostics};
    range_t const range{fixed_t{1}, fixed_t{4}, fixed_t{1}};

    auto expect_sample(int_t x, int_t gain) -> void
    {
        EXPECT_CALL(mock_curve, evaluate(static_cast<scalar_t>(x))).WillOnce(Return(static_cast<scalar_t>(gain)));
        EXPECT_CALL(mock_approximation, evaluate(fixed_t{x})).WillOnce(Return(fixed_t{gain}));
    }

    // drives the real gain target and sweep runner through the executable's operation boundary
    auto sweep(context_t& context, bool fuzzed = false) -> void
    {
        context.operation = "reference sampling";
        auto const evaluate = [this, &context](auto x) { return context.evaluate(curve, x); };
        auto const target = spline::gain_curve_target_t{evaluate};
        auto const reference = [&target](scalar_t x) { return target.gain(x); };
        auto const runner = accuracy_test_runner_t<approximation_t, decltype(reference), metrics_t>{
            approximation_t{&mock_approximation}, reference, output};
        if (fuzzed) runner.run_fuzzed(range, range.step);
        else runner.run_uniform(range);
    }

    auto run() -> int
    {
        return boundary([this](context_t& context) {
            sweep(context);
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
    EXPECT_CALL(mock_curve, evaluate(scalar_t{1})).WillOnce(Throw(exception_t{reason_t::nan}));

    EXPECT_EQ(run(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted during reference sampling: nan; sample input 1\n");
    EXPECT_THAT(output.str(), Not(HasSubstr("diff:")));
}

TEST_F(curve_accuracy_boundary_integration_test_t, partial_sweep_does_not_report_metrics_and_can_retry)
{
    InSequence sequence;
    expect_sample(1, 2);
    EXPECT_CALL(mock_curve, evaluate(scalar_t{2})).WillOnce(Throw(exception_t{reason_t::negative_finite_result}));
    expect_sample(1, 2);
    expect_sample(2, 3);
    expect_sample(3, 5);

    EXPECT_EQ(run(), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted during reference sampling: negative_finite_result; sample input 2\n");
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
    EXPECT_CALL(mock_curve, evaluate(scalar_t{1})).WillOnce(Throw(exception_t{reason_t::negative_infinity}));

    auto const status = boundary([this](context_t& context) {
        sweep(context);
        sweep(context);
        sweep(context);
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    auto const text = output.str();
    auto const first = text.find("diff:");
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(text.find("diff:", first + 1), std::string::npos);
    EXPECT_EQ(
        diagnostics.str(), "Curve accuracy run aborted during reference sampling: negative_infinity; sample input 1\n");
}

TEST_F(curve_accuracy_boundary_integration_test_t, fuzzed_reference_failure_aborts_without_metrics)
{
    InSequence sequence;
    expect_sample(1, 2);
    EXPECT_CALL(mock_curve, evaluate(scalar_t{2})).WillOnce(Throw(exception_t{reason_t::nan}));

    auto const status = boundary([this](context_t& context) {
        sweep(context, true);
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted during reference sampling: nan; sample input 2\n");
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
        .WillOnce(Throw(exception_t{reason_t::nonfinite_derivative}));

    auto const status = boundary([this](context_t& context) {
        context.operation = "spline construction";
        auto const evaluate = [this, &context](auto x) { return context.evaluate(curve, x); };
        auto const target = spline::gain_curve_target_t{evaluate};
        auto approximation = policy_t::spline_t{};
        auto const construction = factory_t{}(approximation, target, policy_t::spline_gain_tolerance);
        if (!construction) return report_construction_failure(diagnostics, construction.error());
        return EXIT_SUCCESS;
    });

    EXPECT_EQ(status, EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted during spline construction: nonfinite_derivative; sample input 128\n");
    EXPECT_TRUE(output.str().empty());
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
