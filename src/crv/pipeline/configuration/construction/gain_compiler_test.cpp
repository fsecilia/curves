// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/overloaded.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler_test_fixture.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <stdexcept>
#include <utility>
#include <variant>

namespace crv::pipeline::configuration::construction {
namespace {

struct gain_compiler_test_t : test::gain_compiler_fixture_t
{
    using interpreted_target_t = model::construction::interpreted_target_t<target_t, scalar_t>;

    // what the target builder passes to the compiler, by whichever continuation it chooses
    using target_builder_result_t
        = std::variant<interpreted_target_t, admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;

    struct mock_target_builder_t
    {
        virtual ~mock_target_builder_t() = default;
        MOCK_METHOD(target_builder_result_t, call, (model::curves_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_target_builder_t> mock_target_builder;

    // passes the mock's result to the continuation for its type
    struct target_builder_t
    {
        using admission_error_t = gain_compiler_test_t::admission_error_t;
        using curve_error_t = gain_compiler_test_t::curve_error_t;
        using input_shaping_error_t = gain_compiler_test_t::input_shaping_error_t;
        using shaping_error_t = gain_compiler_test_t::shaping_error_t;
        mock_target_builder_t* mock;

        auto operator()(model::curves_t const& curves, scalar_t domain_end, auto&& consume, auto&& fail) const
        {
            return std::visit(overloaded_t{
                                  [&](interpreted_target_t interpreted) { return consume(std::move(interpreted)); },
                                  [&](auto error) { return fail(std::move(error)); },
                              },
                mock->call(curves, domain_end));
        }
    };

    using fitting_result_t = std::expected<quality_report_t, spline_error_t>;

    struct mock_gain_fitter_t
    {
        virtual ~mock_gain_fitter_t() = default;
        MOCK_METHOD(fitting_result_t, call, (pipeline_t::gain_t&, interpreted_target_t const&), (const));
    };
    StrictMock<mock_gain_fitter_t> mock_gain_fitter;

    struct gain_fitter_t
    {
        mock_gain_fitter_t* mock;

        auto operator()(pipeline_t::gain_t& gain, interpreted_target_t const& interpreted) const -> fitting_result_t
        {
            return mock->call(gain, interpreted);
        }
    };

    using sut_t = gain_compiler_t<spline_policy_t, target_builder_t, gain_fitter_t>;
    using detail_t = sut_t::error_t::detail_t;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    interpreted_target_t const interpreted{
        .target = {.level = 3}, .domain_end = domain_end, .critical_points = {0.5, 2}};

    sut_t const sut{.build_target = {&mock_target_builder}, .fit_gain = {&mock_gain_fitter}};

    static auto failure(detail_t detail) -> sut_t::result_t
    {
        return std::unexpected{sut_t::error_t{.detail = std::move(detail)}};
    }
};

TEST_F(gain_compiler_test_t, fits_the_target_that_it_builds)
{
    auto const quality = quality_report_t{.spline = limited_report(),
        .integration_error = quality_report_t::integration_error_t{.error = 3, .coordinate = 2}};
    auto sequence = InSequence{};
    EXPECT_CALL(mock_target_builder, call(Ref(curves), domain_end)).WillOnce(Return(interpreted));
    EXPECT_CALL(mock_gain_fitter,
        call(Ref(gain),
            AllOf(Field(&interpreted_target_t::target, interpreted.target),
                Field(&interpreted_target_t::critical_points, interpreted.critical_points))))
        .WillOnce(Return(quality));

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{quality}));
}

// a target can be complete and still have no runtime spline
TEST_F(gain_compiler_test_t, spline_failure_is_preserved)
{
    auto const error = spline_error_t{
        .reason = spline::spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_target_builder, call).WillOnce(Return(interpreted));
    EXPECT_CALL(mock_gain_fitter, call).WillOnce(Return(std::unexpected{error}));

    EXPECT_EQ(sut(gain, curves), failure(error));
}

//
// failures that the target builder returns; the strict mock also proves that nothing is fitted
//

struct curve_failure_case_t
{
    char const* name;
    gain_compiler_test_t::target_builder_result_t result;
    gain_compiler_test_t::detail_t detail;
};

struct gain_compiler_curve_failure_test_t : gain_compiler_test_t, WithParamInterface<curve_failure_case_t>
{};

TEST_P(gain_compiler_curve_failure_test_t, failure_is_preserved)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce(Return(GetParam().result));

    EXPECT_EQ(sut(gain, curves), failure(GetParam().detail));
}

template <typename error_t> auto curve_failure(char const* name, error_t const& error) -> curve_failure_case_t
{
    return {.name = name, .result = error, .detail = error};
}

curve_failure_case_t const curve_failure_cases[] = {
    curve_failure("admission", model::construction::curve_admission_error_t::unsupported_shaping),
    curve_failure("curve", model::authored_curve_error_t{curves::synchronous_error_t::derived_parameter_not_finite}),
    curve_failure("authored_parameter", model::authored_curve_error_t{curves::authored_parameter_error_t{"gamma"}}),
    curve_failure("input_shaping", model::construction::common_input_error_t::input_scale_not_finite),
    curve_failure("shaping", model::construction::common_output_error_t::output_scale_not_finite),
};
INSTANTIATE_TEST_SUITE_P(errors, gain_compiler_curve_failure_test_t, ValuesIn(curve_failure_cases),
    test_name_generator_t<curve_failure_case_t>{});

//
// diagnostics that either dependency throws
//
// How a list captures its diagnostics has its own tests. Which diagnostics the compiler lists is its own contract.
//

enum class compilation_stage_t : uint8_t
{
    building,
    fitting,
};

struct thrown_diagnostic_case_t
{
    char const* name;
    compilation_stage_t stage;
    gain_compiler_test_t::detail_t detail;
};

struct gain_compiler_thrown_diagnostic_test_t : gain_compiler_test_t, WithParamInterface<thrown_diagnostic_case_t>
{
    // throws the detail as its own component would, from whichever call this is
    template <typename result_t> static auto fail() -> result_t
    {
        return std::visit(
            [](auto const& detail) -> result_t {
                if constexpr (requires { diagnostic_message(detail); }) throw diagnostic_exception_t{detail};
                else throw std::logic_error{"case holds an error that is never thrown"};
            },
            GetParam().detail);
    }
};

TEST_P(gain_compiler_thrown_diagnostic_test_t, is_preserved)
{
    if (GetParam().stage == compilation_stage_t::building)
    {
        EXPECT_CALL(mock_target_builder, call).WillOnce([](auto const&...) { return fail<target_builder_result_t>(); });
    }
    else
    {
        EXPECT_CALL(mock_target_builder, call).WillOnce(Return(interpreted));
        EXPECT_CALL(mock_gain_fitter, call).WillOnce([](auto const&...) { return fail<fitting_result_t>(); });
    }

    EXPECT_EQ(sut(gain, curves), failure(GetParam().detail));
}

// evaluation can fail in either stage, so its first case is thrown from both
constexpr auto curve_evaluation_failure = shaping::curve_evaluation_diagnostic_t<float_t>{
    .reason = shaping::curve_evaluation_error_t::nonfinite_derivative,
    .operation = shaping::curve_evaluation_operation_t::output_validation,
    .coordinate = 2.5,
};

thrown_diagnostic_case_t const thrown_diagnostic_cases[] = {
    {"curve_evaluation_while_building", compilation_stage_t::building, curve_evaluation_failure},
    {"curve_evaluation_while_fitting", compilation_stage_t::fitting, curve_evaluation_failure},
    {"quadrature_rule", compilation_stage_t::fitting,
        quadrature::rule_error_t<float_t>{.reason = quadrature::rule_error_reason_t::result_not_finite,
            .operation = quadrature::rule_operation_t::average,
            .left = 1.5,
            .right = 2.5}},
    {"antiderivative", compilation_stage_t::fitting,
        quadrature::antiderivative_error_t<float_t>{
            .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
            .operation = quadrature::antiderivative_operation_t::mean,
            .coordinate = 2.5}},
    {"curve_target", compilation_stage_t::fitting,
        target::curve_target_error_t<float_t>{.reason = target::curve_target_error_reason_t::tangent_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 2.5}},
    {"critical_point", compilation_stage_t::building,
        shaping::critical_point_error_t{
            shaping::critical_point_error_reason_t::negative_infinity, shaping::critical_point_origin_t::nested, 3}},
    {"quadrature_partition", compilation_stage_t::building,
        quadrature::partition_error_t<float_t>{
            .reason = quadrature::partition_error_reason_t::critical_points_not_increasing,
            .index = 4,
            .coordinate = 2.5}},
    {"adaptive", compilation_stage_t::building,
        quadrature::adaptive_error_t<float_t>{
            .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite, .left = 1.5, .right = 2.5}},
    {"antiderivative_cache", compilation_stage_t::building,
        quadrature::antiderivative_cache_error_t<float_t>{
            .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
            .left = 1.5,
            .right = 2.5}},
    {"segment_polynomial", compilation_stage_t::fitting,
        spline::segment_polynomial_error_t<float_t, gain_compiler_test_t::x_t>{
            .reason = spline::segment_polynomial_error_reason_t::local_coefficient_not_finite,
            .degree = 3,
            .left = gain_compiler_test_t::x_t{1},
            .right = gain_compiler_test_t::x_t{2}}},
    {"residual", compilation_stage_t::fitting,
        spline::residual_error_t<float_t, gain_compiler_test_t::x_t>{
            .reason = spline::residual_error_reason_t::metric_error_invalid,
            .left = gain_compiler_test_t::x_t{1},
            .right = gain_compiler_test_t::x_t{2},
            .sample = gain_compiler_test_t::x_t{1},
            .value = -0.5}},
};
INSTANTIATE_TEST_SUITE_P(errors, gain_compiler_thrown_diagnostic_test_t, ValuesIn(thrown_diagnostic_cases),
    test_name_generator_t<thrown_diagnostic_case_t>{});

// 5 errors are returned and 10 are thrown
static_assert(std::variant_size_v<gain_compiler_test_t::detail_t> == 15, "add a case for the new error");

//
// exceptions that the compiler does not expect
//

// the production policy proves its domain end valid, so this failure would be a bug
TEST_F(gain_compiler_test_t, domain_end_failure_propagates)
{
    using domain_end_error_t = model::construction::domain_end_error_t<scalar_t>;
    auto const error = domain_end_error_t{
        .reason = model::construction::domain_end_error_reason_t::not_positive, .domain_end = -3.5};
    EXPECT_CALL(mock_target_builder, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<domain_end_error_t>(error));
}

TEST_F(gain_compiler_test_t, unrelated_exception_while_fitting_propagates)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce(Return(interpreted));
    EXPECT_CALL(mock_gain_fitter, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

} // namespace
} // namespace crv::pipeline::configuration::construction
