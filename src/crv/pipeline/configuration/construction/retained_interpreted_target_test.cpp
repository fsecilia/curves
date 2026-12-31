// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "retained_interpreted_target.hpp"
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <gmock/gmock.h>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace crv::pipeline::configuration::construction {
namespace {

struct retained_interpreted_target_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using interface_t = retained_target_t<spline_policy_t>;
    using scalar_t = interface_t::scalar_t;
    using x_t = interface_t::x_t;
    using gain_t = interface_t::gain_t;
    using sample_t = interface_t::sample_t;
    using samples_t = std::vector<sample_t>;
    using sampling_error_t = interface_t::sampling_error_t;
    using sampling_result_t = interface_t::sampling_result_t;
    using gain_error_t = interface_t::gain_error_t;
    using gain_result_t = interface_t::gain_result_t;
    using quality_report_t = interface_t::quality_report_t;
    using evaluation_error_t = interface_t::evaluation_error_t;
    using integration_report_t = interface_t::integration_report_t;
    using coordinate_error_t = target::trace_coordinate_error_t<scalar_t>;
    using coordinates_t = std::vector<scalar_t>;
    using spline_report_t = spline_policy_t::refinement_report_t;
    using spline_error_t = spline::spline_construction_error_t<x_t>;
    using fitting_result_t = std::expected<quality_report_t, spline_error_t>;

    // Each instance can be told apart, and can only be moved. An operation that copied its target would not compile.
    struct target_t
    {
        scalar_t level;

        explicit target_t(scalar_t level) noexcept : level{level} {}
        target_t(target_t&&) = default;
    };
    using interpreted_target_t = model::construction::interpreted_target_t<target_t, scalar_t>;

    struct mock_trace_sampler_t
    {
        virtual ~mock_trace_sampler_t() = default;
        MOCK_METHOD(samples_t, call, (scalar_t level, scalar_t domain_end, coordinates_t const&), (const));
    };
    StrictMock<mock_trace_sampler_t> mock_trace_sampler;

    struct trace_sampler_t
    {
        mock_trace_sampler_t* mock;

        auto operator()(target_t const& target, scalar_t domain_end, std::span<scalar_t const> coordinates) const
            -> samples_t
        {
            return mock->call(target.level, domain_end, coordinates_t{coordinates.begin(), coordinates.end()});
        }
    };

    struct mock_gain_fitter_t
    {
        virtual ~mock_gain_fitter_t() = default;
        MOCK_METHOD(fitting_result_t, call, (gain_t&, scalar_t level), (const));
    };
    StrictMock<mock_gain_fitter_t> mock_gain_fitter;

    struct gain_fitter_t
    {
        mock_gain_fitter_t* mock;

        auto operator()(gain_t& gain, interpreted_target_t const& interpreted) const -> fitting_result_t
        {
            return mock->call(gain, interpreted.target.level);
        }
    };

    using concrete_t
        = retained_interpreted_target_t<spline_policy_t, interpreted_target_t, trace_sampler_t, gain_fitter_t>;

    static_assert(!std::is_copy_constructible_v<concrete_t> && !std::is_move_constructible_v<concrete_t>);
    static_assert(std::has_virtual_destructor_v<interface_t>);

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto first_query = scalar_t{0.125};
    static constexpr auto level = scalar_t{5};

    std::vector<scalar_t> const critical_points{2, 3};
    integration_report_t const integration{.achieved_error = 0.5,
        .max_error = 0.25,
        .refinement_limited = true,
        .limited_gain_error = quadrature::mean_error_t<scalar_t>{.error = 0.125, .coordinate = 7}};

    // tests only see the interface, as a consumer does
    std::shared_ptr<interface_t const> const sut
        = std::make_shared<concrete_t const>(interpreted_target_t{.target = target_t{level},
                                                 .domain_end = domain_end,
                                                 .first_query = first_query,
                                                 .critical_points = critical_points,
                                                 .integration = integration},
            trace_sampler_t{&mock_trace_sampler}, gain_fitter_t{&mock_gain_fitter});

    coordinates_t const coordinates{7, 0, 7};
    samples_t const samples{{.gain = 1, .differential_sensitivity = 2, .transfer_elasticity = 2},
        {.gain = 0, .differential_sensitivity = 0, .transfer_elasticity = std::nullopt},
        {.gain = 1, .differential_sensitivity = 2, .transfer_elasticity = 2}};
    quality_report_t const quality{.spline = spline_report_t{.requested_tolerance = 0.25}};
    gain_t gain{};

    template <typename error_t> static auto sampling_failure(error_t const& error) -> sampling_result_t
    {
        return std::unexpected{sampling_error_t{.detail = error}};
    }

    template <typename error_t> static auto gain_failure(error_t const& error) -> gain_result_t
    {
        return std::unexpected{gain_error_t{.detail = error}};
    }
};

TEST_F(retained_interpreted_target_test_t, describes_its_target)
{
    EXPECT_EQ(sut->domain_end(), domain_end);
    EXPECT_EQ(sut->first_query(), first_query);
    EXPECT_EQ(sut->critical_points(), critical_points);
    EXPECT_EQ(sut->integration(), integration);
}

//
// integration quality
//

struct excessive_integration_error_case_t
{
    char const* name;
    std::optional<retained_interpreted_target_test_t::integration_report_t> report;
    bool is_excessive;
};

struct retained_interpreted_target_excessive_error_test_t : retained_interpreted_target_test_t,
                                                            WithParamInterface<excessive_integration_error_case_t>
{
    // creates the report of an integration that stopped early
    static constexpr auto limited_report(scalar_t gain_error) -> integration_report_t
    {
        return {.achieved_error = 0.5,
            .max_error = 0.25,
            .refinement_limited = true,
            .limited_gain_error = quadrature::mean_error_t<scalar_t>{.error = gain_error, .coordinate = 7}};
    }
};

TEST_P(retained_interpreted_target_excessive_error_test_t, reports_only_error_above_published_tolerance)
{
    auto const& [name, report, is_excessive] = GetParam();
    auto const target = concrete_t{
        interpreted_target_t{
            .target = target_t{level}, .domain_end = domain_end, .critical_points = {}, .integration = report},
        trace_sampler_t{&mock_trace_sampler}, gain_fitter_t{&mock_gain_fitter}};

    EXPECT_EQ(target.excessive_integration_error(), is_excessive ? report->limited_gain_error : std::nullopt);
}

constexpr auto published_tolerance = retained_interpreted_target_test_t::interface_t::gain_tolerance;
excessive_integration_error_case_t const excessive_integration_error_cases[] = {
    {"gain", std::nullopt, false},
    {"settled", retained_interpreted_target_test_t::integration_report_t{.achieved_error = 0.5, .max_error = 0.25},
        false},
    {"at_tolerance", retained_interpreted_target_excessive_error_test_t::limited_report(published_tolerance), false},
    {"above_tolerance", retained_interpreted_target_excessive_error_test_t::limited_report(2 * published_tolerance),
        true},
};
INSTANTIATE_TEST_SUITE_P(reports, retained_interpreted_target_excessive_error_test_t,
    ValuesIn(excessive_integration_error_cases), test_name_generator_t<excessive_integration_error_case_t>{});

//
// sampling
//

TEST_F(retained_interpreted_target_test_t, samples_kept_target_over_its_domain)
{
    EXPECT_CALL(mock_trace_sampler, call(level, domain_end, coordinates)).WillOnce(Return(samples));
    EXPECT_EQ(sut->sample_traces(coordinates), samples);
}

TEST_F(retained_interpreted_target_test_t, samples_again_after_a_failed_batch)
{
    auto const error = coordinate_error_t{
        .reason = target::trace_coordinate_error_reason_t::outside_domain, .coordinate = 300, .domain_end = domain_end};
    EXPECT_CALL(mock_trace_sampler, call(level, domain_end, coordinates_t{300})).WillOnce(throw_diagnostic_t{error});
    EXPECT_CALL(mock_trace_sampler, call(level, domain_end, coordinates)).WillOnce(Return(samples));

    ASSERT_EQ(sut->sample_traces(coordinates_t{300}), sampling_failure(error));
    EXPECT_EQ(sut->sample_traces(coordinates), samples);
}

//
// fitting
//

TEST_F(retained_interpreted_target_test_t, fits_kept_target)
{
    EXPECT_CALL(mock_gain_fitter, call(Ref(gain), level)).WillOnce(Return(quality));
    EXPECT_EQ(sut->compile_gain(gain), (gain_result_t{quality}));
}

// a target can be complete and still have no runtime spline
TEST_F(retained_interpreted_target_test_t, target_survives_spline_failure)
{
    auto const error = spline_error_t{
        .reason = spline::spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_gain_fitter, call(_, level)).WillOnce(Return(std::unexpected{error}));
    EXPECT_CALL(mock_trace_sampler, call(level, domain_end, coordinates)).WillOnce(Return(samples));

    ASSERT_EQ(sut->compile_gain(gain), gain_failure(error));
    EXPECT_EQ(sut->sample_traces(coordinates), samples);
}

TEST_F(retained_interpreted_target_test_t, segment_polynomial_failure_is_translated)
{
    auto const error = spline::segment_polynomial_error_t<scalar_t, x_t>{
        .reason = spline::segment_polynomial_error_reason_t::local_coefficient_not_finite,
        .degree = 3,
        .left = x_t{1},
        .right = x_t{2},
    };
    EXPECT_CALL(mock_gain_fitter, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_EQ(sut->compile_gain(gain), gain_failure(error));
}

TEST_F(retained_interpreted_target_test_t, residual_failure_is_translated)
{
    auto const error = spline::residual_error_t<scalar_t, x_t>{
        .reason = spline::residual_error_reason_t::metric_error_invalid,
        .left = x_t{1},
        .right = x_t{2},
        .sample = x_t{1},
        .value = -0.5,
    };
    EXPECT_CALL(mock_gain_fitter, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_EQ(sut->compile_gain(gain), gain_failure(error));
}

//
// evaluation failures, which either operation can meet
//

struct retained_target_evaluation_case_t
{
    char const* name;
    retained_interpreted_target_test_t::evaluation_error_t error;
};

struct retained_interpreted_target_evaluation_test_t : retained_interpreted_target_test_t,
                                                       WithParamInterface<retained_target_evaluation_case_t>
{
    // throws the detail as the exception that its own component would
    [[noreturn]] static auto fail() -> void
    {
        std::visit(
            [] [[noreturn]] (auto const& detail) { throw diagnostic_exception_t{detail}; }, GetParam().error.detail);
        std::unreachable();
    }
};

TEST_P(retained_interpreted_target_evaluation_test_t, sampling_reports_it)
{
    EXPECT_CALL(mock_trace_sampler, call).WillOnce([](auto const&...) -> samples_t { fail(); });
    EXPECT_EQ(sut->sample_traces(coordinates), sampling_failure(GetParam().error));
}

TEST_P(retained_interpreted_target_evaluation_test_t, fitting_reports_it)
{
    EXPECT_CALL(mock_gain_fitter, call).WillOnce([](auto const&...) -> fitting_result_t { fail(); });
    EXPECT_EQ(sut->compile_gain(gain), gain_failure(GetParam().error));
}

retained_target_evaluation_case_t const evaluation_cases[] = {
    {"curve",
        {shaping::curve_evaluation_diagnostic_t<float_t>{
            .reason = shaping::curve_evaluation_error_t::nonfinite_derivative,
            .operation = shaping::curve_evaluation_operation_t::output_validation,
            .coordinate = 2.5}}},
    {"quadrature_rule",
        {quadrature::rule_error_t<float_t>{.reason = quadrature::rule_error_reason_t::result_not_finite,
            .operation = quadrature::rule_operation_t::average,
            .left = 1.5,
            .right = 2.5}}},
    {"antiderivative",
        {quadrature::antiderivative_error_t<float_t>{
            .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
            .operation = quadrature::antiderivative_operation_t::mean,
            .coordinate = 2.5}}},
    {"target",
        {target::curve_target_error_t<float_t>{.reason = target::curve_target_error_reason_t::tangent_not_finite,
            .operation = target::curve_target_operation_t::transfer_jet,
            .coordinate = 2.5}}},
};
INSTANTIATE_TEST_SUITE_P(errors, retained_interpreted_target_evaluation_test_t, ValuesIn(evaluation_cases),
    test_name_generator_t<retained_target_evaluation_case_t>{});

//
// exceptions that neither operation expects
//

TEST_F(retained_interpreted_target_test_t, unrelated_sampling_exception_propagates)
{
    EXPECT_CALL(mock_trace_sampler, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));
    EXPECT_THAT([&] { static_cast<void>(sut->sample_traces(coordinates)); },
        ThrowsMessage<std::runtime_error>("unrelated failure"));
}

TEST_F(retained_interpreted_target_test_t, unrelated_fitting_exception_propagates)
{
    EXPECT_CALL(mock_gain_fitter, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));
    EXPECT_THAT(
        [&] { static_cast<void>(sut->compile_gain(gain)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

// the target is evaluated in one precision, so a failure in another did not come from it
TEST_F(retained_interpreted_target_test_t, evaluation_failure_in_another_precision_propagates)
{
    using other_error_t = target::curve_target_error_t<float32_t>;
    static_assert(!std::same_as<other_error_t, target::curve_target_error_t<scalar_t>>);
    auto const error = other_error_t{.reason = target::curve_target_error_reason_t::tangent_not_finite,
        .operation = target::curve_target_operation_t::transfer_jet,
        .coordinate = 2.5f};
    EXPECT_CALL(mock_trace_sampler, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sut->sample_traces(coordinates)); }, throws_diagnostic<other_error_t>(error));
}

} // namespace
} // namespace crv::pipeline::configuration::construction
