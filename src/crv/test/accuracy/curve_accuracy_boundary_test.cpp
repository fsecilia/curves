// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_accuracy_boundary.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <sstream>

namespace crv::accuracy {
namespace {

struct curve_accuracy_context_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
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
        auto operator()(scalar_t input) const -> scalar_t { return mock->evaluate(input); }
        auto operator()(jet_t input) const -> jet_t { return mock->evaluate(input); }
    };
    curve_t const curve{&mock_curve};
    curve_accuracy_context_t<scalar_t> context;
};

TEST_F(curve_accuracy_context_test_t, forwards_scalar_input_and_result)
{
    EXPECT_CALL(mock_curve, evaluate(scalar_t{2})).WillOnce(Return(scalar_t{7}));
    EXPECT_EQ(context.evaluate(curve, scalar_t{2}), scalar_t{7});
    EXPECT_FALSE(context.coordinate);
}

TEST_F(curve_accuracy_context_test_t, forwards_jet_input_and_result)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t{2.0, 3.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_EQ(context.evaluate(curve, (jet_t{2.0, 3.0})), (jet_t{7.0, 11.0}));
    EXPECT_FALSE(context.coordinate);
}

TEST_F(curve_accuracy_context_test_t, preserves_the_evaluation_exception_and_records_the_primal_input)
{
    EXPECT_CALL(mock_curve, evaluate(jet_t{2.0, 3.0})).WillOnce(Throw(exception_t{reason_t::nonfinite_input_tangent}));
    try
    {
        context.evaluate(curve, jet_t{2.0, 3.0});
        FAIL() << "expected evaluation exception";
    }
    catch (exception_t const& error)
    {
        EXPECT_EQ(error.reason, reason_t::nonfinite_input_tangent);
    }
    EXPECT_EQ(context.coordinate, scalar_t{2});
}

struct curve_accuracy_boundary_test_t : Test
{
    using scalar_t = float_t;
    using context_t = curve_accuracy_context_t<scalar_t>;
    using reason_t = shaping::curve_evaluation_error_t;
    using exception_t = shaping::curve_evaluation_exception_t;

    struct mock_run_t
    {
        virtual ~mock_run_t() = default;
        MOCK_METHOD(int, call, (context_t&), (const));
    };
    StrictMock<mock_run_t> mock_run;

    struct run_t
    {
        mock_run_t* mock;
        auto operator()(context_t& context) const -> int { return mock->call(context); }
    };
    run_t const run{&mock_run};
    std::ostringstream diagnostics;
    curve_accuracy_boundary_t<scalar_t> boundary{diagnostics};
};

TEST_F(curve_accuracy_boundary_test_t, returns_the_operations_success_status)
{
    EXPECT_CALL(mock_run, call(_)).WillOnce(Return(EXIT_SUCCESS));
    EXPECT_EQ(boundary(run), EXIT_SUCCESS);
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, returns_the_operations_failure_status)
{
    EXPECT_CALL(mock_run, call(_)).WillOnce(Return(EXIT_FAILURE));
    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(curve_accuracy_boundary_test_t, retries_with_fresh_context_and_reports_unknown_coordinate_without_a_sample)
{
    InSequence sequence;
    EXPECT_CALL(mock_run, call(_)).WillOnce([](context_t& context) -> int {
        context.operation = "reference sampling";
        context.coordinate = scalar_t{3};
        throw exception_t{reason_t::unexpected_positive_infinity};
    });
    EXPECT_CALL(mock_run, call(_)).WillOnce(Throw(exception_t{reason_t::positive_infinite_primal}));

    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(),
        "Curve accuracy run aborted during reference sampling: unexpected_positive_infinity; sample input 3\n");
    diagnostics.str("");
    EXPECT_EQ(boundary(run), EXIT_FAILURE);
    EXPECT_EQ(diagnostics.str(), "Curve accuracy run aborted during setup: positive_infinite_primal\n");
}

TEST_F(curve_accuracy_boundary_test_t, explicit_spline_failure_remains_distinct)
{
    using fixed_t = crv::fixed_t<int64_t, 16>;
    using construction_reason_t = spline::spline_construction_error_reason_t;
    auto const error = spline::spline_construction_error_t<fixed_t>{
        construction_reason_t::minimum_interval_width, fixed_t{1}, fixed_t{2}};

    EXPECT_EQ(report_construction_failure(diagnostics, error), EXIT_FAILURE);
    EXPECT_EQ(
        diagnostics.str(), "Spline construction failed: minimum_interval_width; interval [65536 (1), 131072 (2)]\n");
}

} // namespace
} // namespace crv::accuracy
