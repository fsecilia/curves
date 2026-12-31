// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "gain_compiler.hpp"
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/model/construction/critical_point_builder.hpp>
#include <crv/model/construction/interpreted_target_builder.hpp>
#include <crv/overloaded.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler_test_fixture.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <exception>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace crv::pipeline::configuration::construction {
namespace {

struct gain_compiler_test_t : test::gain_compiler_fixture_t
{
    using interpreted_target_t = model::construction::interpreted_target_t<target_t, scalar_t>;
    using integration_report_t = model::construction::integration_report_t<scalar_t>;

    // what the target builder passes to the compiler, by whichever continuation it chooses
    using target_builder_result_t
        = std::variant<interpreted_target_t, admission_error_t, curve_error_t, shaping_error_t>;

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

    using sut_t = compiler_t<target_builder_t>;
    using detail_t = sut_t::error_t::detail_t;

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};

    sut_t const sut{.build_target = {&mock_target_builder}, .build_spline = {&mock_spline_factory}};

    static auto failure(detail_t detail) -> sut_t::result_t
    {
        return std::unexpected{sut_t::error_t{.detail = std::move(detail)}};
    }

    auto expect_target(std::optional<integration_report_t> integration = std::nullopt) -> void
    {
        EXPECT_CALL(mock_target_builder, call)
            .WillOnce(Return(interpreted_target_t{
                .target = {}, .domain_end = domain_end, .critical_points = {}, .integration = integration}));
    }
};

// 0.1 is not on the fixed grid, and the smallest scalar rounds onto the origin, where the spline already has a knot
TEST_F(gain_compiler_test_t, fits_spline_to_target_at_its_rounded_critical_points)
{
    auto const interpreted = interpreted_target_t{.target = {.level = 3},
        .domain_end = domain_end,
        .critical_points = {std::numeric_limits<scalar_t>::denorm_min(), 0.1, 2}};
    auto const knots = std::vector<x_t>{to_fixed<x_t>(0.1), x_t{2}};
    auto sequence = InSequence{};
    EXPECT_CALL(mock_target_builder, call(Ref(curves), domain_end)).WillOnce(Return(interpreted));
    EXPECT_CALL(mock_spline_factory,
        call(Ref(gain), interpreted.target, scalar_t{spline_policy_t::spline_gain_tolerance}, knots))
        .WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{quality_report_t{.spline = limited_report()}}));
}

// an integration that settled has an accuracy, but nothing to report
TEST_F(gain_compiler_test_t, settled_integration_is_published_without_error)
{
    expect_target(integration_report_t{.achieved_error = 0.5, .max_error = 0.25});
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves), (sut_t::result_t{quality_report_t{.spline = limited_report()}}));
}

// Compilation is best effort, so the spline is still fitted. The compiler reports the error without judging it.
TEST_F(gain_compiler_test_t, limited_integration_is_published_with_its_error)
{
    auto const integration_error = quality_report_t::integration_error_t{.error = 3, .coordinate = 2};
    expect_target(integration_report_t{
        .achieved_error = 0.5, .max_error = 0.25, .refinement_limited = true, .limited_gain_error = integration_error});
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(limited_report()));

    EXPECT_EQ(sut(gain, curves),
        (sut_t::result_t{quality_report_t{.spline = limited_report(), .integration_error = integration_error}}));
}

// a target can be complete and still have no runtime spline
TEST_F(gain_compiler_test_t, spline_failure_is_preserved)
{
    auto const error = spline::spline_construction_error_t<x_t>{
        .reason = spline::spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{1},
        .right = x_t{2},
    };
    expect_target();
    EXPECT_CALL(mock_spline_factory, call).WillOnce(Return(std::unexpected{error}));

    EXPECT_EQ(sut(gain, curves), failure(error));
}

// a wrapped failure belongs to whoever wrapped it
TEST_F(gain_compiler_test_t, adaptive_failure_nested_in_unrelated_exception_propagates)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce([](auto const&...) -> target_builder_result_t {
        try
        {
            throw quadrature::adaptive_exception_t<scalar_t>{{
                .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
                .left = 1.5,
                .right = 2.5,
            }};
        }
        catch (quadrature::adaptive_exception_t<scalar_t> const&)
        {
            std::throw_with_nested(std::runtime_error{"unrelated failure"});
        }
    });

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

// every way that the target builder reports a failure
struct curve_failure_case_t
{
    char const* name;
    gain_compiler_test_t::target_builder_result_t result;
    gain_compiler_test_t::detail_t detail;
};

struct gain_compiler_curve_failure_test_t : gain_compiler_test_t, WithParamInterface<curve_failure_case_t>
{
    gain_compiler_curve_failure_test_t() { EXPECT_CALL(mock_target_builder, call).WillOnce(Return(GetParam().result)); }
};

// the strict mocks also prove that no spline is built
TEST_P(gain_compiler_curve_failure_test_t, failure_is_preserved)
{
    EXPECT_EQ(sut(gain, curves), failure(GetParam().detail));
}

TEST_P(gain_compiler_curve_failure_test_t, failure_leaves_destination_unchanged)
{
    gain.extend_final_tangent.y0 = pipeline_t::gain_t::y_t{1};
    auto const before = gain;

    ASSERT_FALSE(sut(gain, curves));
    EXPECT_EQ(gain, before);
}

template <typename error_t> auto curve_failure(char const* name, error_t const& error) -> curve_failure_case_t
{
    return {.name = name, .result = error, .detail = error};
}

curve_failure_case_t const curve_failure_cases[] = {
    curve_failure("admission", model::construction::curve_admission_error_t::unsupported_shaping),
    curve_failure("curve", model::authored_curve_error_t{curves::synchronous_error_t::derived_parameter_not_finite}),
    curve_failure("authored_parameter", model::authored_curve_error_t{curves::authored_parameter_error_t{"gamma"}}),
    curve_failure("shaping", model::construction::common_output_error_t::output_scale_not_finite),
};
INSTANTIATE_TEST_SUITE_P(errors, gain_compiler_curve_failure_test_t, ValuesIn(curve_failure_cases),
    test_name_generator_t<curve_failure_case_t>{});

enum class compilation_stage_t : uint8_t
{
    target,
    spline,
};

// A target is evaluated while it is built and again while a spline is fitted to it, so either stage can throw.
struct gain_compiler_exception_test_t : gain_compiler_test_t, WithParamInterface<compilation_stage_t>
{
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    // succeeds through every stage before the failing one, which throws
    template <typename action_t> auto expect_failure(action_t const& action) -> void
    {
        if (GetParam() == compilation_stage_t::target)
        {
            EXPECT_CALL(mock_target_builder, call).WillOnce(action);
            return;
        }
        expect_target();
        EXPECT_CALL(mock_spline_factory, call).WillOnce(action);
    }
};

TEST_P(gain_compiler_exception_test_t, evaluation_failure_is_translated)
{
    auto const error = evaluation_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nonfinite_derivative,
        .operation = shaping::curve_evaluation_operation_t::output_validation,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, unrelated_exception_propagates)
{
    expect_failure(Throw(std::runtime_error{"unrelated failure"}));

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

// the compiler handles only the precision that it evaluates
TEST_P(gain_compiler_exception_test_t, evaluation_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = shaping::curve_evaluation_diagnostic_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, evaluation_diagnostic_t>);
    auto const error = other_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, critical_point_failure_is_translated)
{
    auto const error = shaping::critical_point_error_t{
        shaping::critical_point_error_reason_t::negative_infinity, shaping::critical_point_origin_t::nested, 3};
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

// the production policy proves its domain end valid, so this failure has no compilation error
TEST_P(gain_compiler_exception_test_t, domain_end_failure_propagates)
{
    using domain_end_error_t = model::construction::domain_end_error_t<scalar_t>;
    auto const error = domain_end_error_t{
        .reason = model::construction::domain_end_error_reason_t::not_positive, .domain_end = -3.5};
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<domain_end_error_t>(error));
}

TEST_P(gain_compiler_exception_test_t, quadrature_partition_failure_is_translated)
{
    auto const error = quadrature::partition_error_t<scalar_t>{
        .reason = quadrature::partition_error_reason_t::critical_points_not_increasing, .index = 4, .coordinate = 2.5};
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, quadrature_rule_failure_is_translated)
{
    auto const error = quadrature::rule_error_t<scalar_t>{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::average,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, quadrature_rule_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::rule_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::rule_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::rule_error_reason_t::result_not_finite,
        .operation = quadrature::rule_operation_t::average,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, adaptive_failure_is_translated)
{
    auto const error = quadrature::adaptive_error_t<scalar_t>{
        .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, adaptive_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::adaptive_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::adaptive_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, cache_construction_failure_is_translated)
{
    auto const error = quadrature::antiderivative_cache_error_t<scalar_t>{
        .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        .left = 1.5,
        .right = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, cache_construction_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::antiderivative_cache_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::antiderivative_cache_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        .left = 1.5f,
        .right = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, antiderivative_failure_is_translated)
{
    auto const error = quadrature::antiderivative_error_t<scalar_t>{
        .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
        .operation = quadrature::antiderivative_operation_t::mean,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, antiderivative_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = quadrature::antiderivative_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, quadrature::antiderivative_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
        .operation = quadrature::antiderivative_operation_t::mean,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, curve_target_failure_is_translated)
{
    auto const error = spline::curve_target_error_t<scalar_t>{
        .reason = spline::curve_target_error_reason_t::tangent_not_finite,
        .operation = spline::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, curve_target_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::curve_target_error_t<float32_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::curve_target_error_t<scalar_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::curve_target_error_reason_t::tangent_not_finite,
        .operation = spline::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_is_translated)
{
    auto const error = spline::segment_polynomial_error_t<scalar_t, x_t>{
        .reason = spline::segment_polynomial_error_reason_t::local_coefficient_not_finite,
        .degree = 3,
        .left = x_t{1},
        .right = x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::segment_polynomial_error_t<float32_t, x_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::segment_polynomial_error_t<scalar_t, x_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::left_tangent_not_finite,
        .degree = std::nullopt,
        .left = x_t{1},
        .right = x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, segment_polynomial_failure_in_another_fixed_format_propagates)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::segment_polynomial_error_t<scalar_t, other_x_t>;
    static_assert(!std::same_as<other_x_t, x_t>);
    auto const error = other_diagnostic_t{
        .reason = spline::segment_polynomial_error_reason_t::left_tangent_not_finite,
        .degree = std::nullopt,
        .left = other_x_t{1},
        .right = other_x_t{2},
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_is_translated)
{
    auto const error = spline::residual_error_t<scalar_t, x_t>{
        .reason = spline::residual_error_reason_t::weighted_error_not_finite,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1} + (x_t{1} >> 1),
        .value = std::numeric_limits<scalar_t>::infinity(),
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_EQ(sut(gain, curves), failure(error));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_in_another_precision_propagates)
{
    using other_diagnostic_t = spline::residual_error_t<float32_t, x_t>;
    static_assert(!std::same_as<other_diagnostic_t, spline::residual_error_t<scalar_t, x_t>>);
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1},
        .value = -0.5f,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

TEST_P(gain_compiler_exception_test_t, residual_failure_in_another_fixed_format_propagates)
{
    using other_x_t = fixed_t<int64_t, 16>;
    using other_diagnostic_t = spline::residual_error_t<scalar_t, other_x_t>;
    static_assert(!std::same_as<other_x_t, x_t>);
    auto const error = other_diagnostic_t{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = other_x_t{1},
        .right = other_x_t{2},
        .sample = other_x_t{1},
        .value = -0.5,
    };
    expect_failure(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut(gain, curves)); }, throws_diagnostic<other_diagnostic_t>(error));
}

INSTANTIATE_TEST_SUITE_P(
    stages, gain_compiler_exception_test_t, Values(compilation_stage_t::target, compilation_stage_t::spline));

} // namespace
} // namespace crv::pipeline::configuration::construction
