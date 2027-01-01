// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "retained_target_builder.hpp"
#include <crv/overloaded.hpp>
#include <crv/spline/default_spline_policy.hpp>
#include <crv/spline/pipeline_config.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <concepts>
#include <gmock/gmock.h>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace crv::pipeline::configuration::construction {
namespace {

struct retained_target_builder_test_t : Test
{
    using spline_policy_t = spline::default_spline_policy_t<float_t, spline::prod_pipeline_config_t>;
    using scalar_t = spline_policy_t::scalar_t;
    using x_t = spline_policy_t::x_t;
    using gain_t = spline_policy_t::spline_t;
    using sample_t = target::trace_sample_t<scalar_t>;
    using samples_t = std::vector<sample_t>;
    using quality_report_t = gain_quality_report_t<spline_policy_t::refinement_report_t>;
    using fitting_result_t = std::expected<quality_report_t, spline::spline_construction_error_t<x_t>>;
    using integration_report_t = model::construction::integration_report_t<scalar_t>;

    enum class admission_error_t
    {
        rejected,
    };
    enum class curve_error_t
    {
        rejected,
    };
    enum class input_shaping_error_t
    {
        rejected,
    };
    enum class shaping_error_t
    {
        rejected,
    };

    // can only be moved, so a builder that copied it would not compile
    struct target_t
    {
        scalar_t level;

        explicit target_t(scalar_t level) noexcept : level{level} {}
        target_t(target_t&&) = default;
    };
    using interpreted_target_t = model::construction::interpreted_target_t<target_t, scalar_t>;

    // describes a target, since the mock cannot copy one
    struct built_target_t
    {
        scalar_t level;
        std::vector<scalar_t> critical_points;
        std::optional<integration_report_t> integration;
    };
    using target_builder_result_t
        = std::variant<built_target_t, admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;

    struct mock_target_builder_t
    {
        virtual ~mock_target_builder_t() = default;
        MOCK_METHOD(target_builder_result_t, call, (model::curves_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_target_builder_t> mock_target_builder;

    // passes the mock's result to the continuation for its type
    struct target_builder_t
    {
        using admission_error_t = retained_target_builder_test_t::admission_error_t;
        using curve_error_t = retained_target_builder_test_t::curve_error_t;
        using input_shaping_error_t = retained_target_builder_test_t::input_shaping_error_t;
        using shaping_error_t = retained_target_builder_test_t::shaping_error_t;

        mock_target_builder_t* mock;

        auto operator()(model::curves_t const& curves, scalar_t domain_end, auto&& consume, auto&& fail) const
        {
            return std::visit(overloaded_t{
                                  [&](built_target_t const& built) {
                                      return consume(interpreted_target_t{.target = target_t{built.level},
                                          .domain_end = domain_end,
                                          .critical_points = built.critical_points,
                                          .integration = built.integration});
                                  },
                                  [&](auto error) { return fail(error); },
                              },
                mock->call(curves, domain_end));
        }
    };

    struct mock_trace_sampler_t
    {
        virtual ~mock_trace_sampler_t() = default;
        MOCK_METHOD(samples_t, call, (scalar_t level), (const));
    };
    StrictMock<mock_trace_sampler_t> mock_trace_sampler;

    struct trace_sampler_t
    {
        mock_trace_sampler_t* mock;

        auto operator()(target_t const& target, scalar_t, std::span<scalar_t const>) const -> samples_t
        {
            return mock->call(target.level);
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

    using sut_t = retained_target_builder_t<spline_policy_t, target_builder_t, trace_sampler_t, gain_fitter_t>;
    using product_t = sut_t::product_t;
    using error_t = sut_t::error_t;

    // what a consumer stores can be copied and default constructed, and gives no way to change the target
    static_assert(std::copyable<product_t> && std::default_initializable<product_t>);
    static_assert(std::is_const_v<product_t::element_type>);

    static constexpr auto domain_end = scalar_t{spline_policy_t::domain_end};
    static constexpr auto level = scalar_t{5};

    model::curves_t curves;

    auto create_sut() -> sut_t
    {
        return {
            .build_target = {&mock_target_builder},
            .sample = {&mock_trace_sampler},
            .fit_gain = {&mock_gain_fitter},
        };
    }

    auto expect_target() -> void
    {
        EXPECT_CALL(mock_target_builder, call)
            .WillOnce(Return(built_target_t{.level = level, .critical_points = {}, .integration = {}}));
    }
};

// the strict mocks also prove that nothing is sampled or fitted until asked for
TEST_F(retained_target_builder_test_t, keeps_target_built_over_domain_of_spline)
{
    auto const integration = integration_report_t{.achieved_error = 0.5, .max_error = 0.25};
    EXPECT_CALL(mock_target_builder, call(Ref(curves), domain_end))
        .WillOnce(Return(built_target_t{.level = level, .critical_points = {2, 3}, .integration = integration}));

    auto const result = create_sut()(curves);

    ASSERT_TRUE(result);
    EXPECT_EQ((*result)->domain_end(), domain_end);
    EXPECT_THAT((*result)->critical_points(), ElementsAre(2, 3));
    EXPECT_EQ((*result)->integration(), integration);
}

// each builder is a temporary, so the product cannot refer to it
TEST_F(retained_target_builder_test_t, product_samples_its_target_with_the_sampler)
{
    auto const samples = samples_t{{.gain = 1, .differential_sensitivity = 2, .transfer_elasticity = 2}};
    expect_target();
    EXPECT_CALL(mock_trace_sampler, call(level)).WillOnce(Return(samples));

    auto const retained = create_sut()(curves).value();

    EXPECT_EQ(retained->sample_traces({}), samples);
}

TEST_F(retained_target_builder_test_t, product_fits_its_target_with_the_gain_fitter)
{
    auto const quality = quality_report_t{.spline = {.requested_tolerance = 0.25}};
    auto gain = gain_t{};
    expect_target();
    EXPECT_CALL(mock_gain_fitter, call(Ref(gain), level)).WillOnce(Return(quality));

    EXPECT_EQ(create_sut()(curves).value()->compile_gain(gain), quality);
}

//
// failures
//

// every way that the target builder reports a failure
struct construction_failure_case_t
{
    char const* name;
    retained_target_builder_test_t::target_builder_result_t result;
    retained_target_builder_test_t::error_t error;
};

struct retained_target_builder_failure_test_t : retained_target_builder_test_t,
                                                WithParamInterface<construction_failure_case_t>
{};

TEST_P(retained_target_builder_failure_test_t, error_is_preserved)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce(Return(GetParam().result));

    auto const result = create_sut()(curves);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

template <typename error_t> auto construction_failure(char const* name, error_t error) -> construction_failure_case_t
{
    return {.name = name, .result = error, .error = {.detail = error}};
}

construction_failure_case_t const construction_failure_cases[] = {
    construction_failure("admission", retained_target_builder_test_t::admission_error_t::rejected),
    construction_failure("curve", retained_target_builder_test_t::curve_error_t::rejected),
    construction_failure("input_shaping", retained_target_builder_test_t::input_shaping_error_t::rejected),
    construction_failure("shaping", retained_target_builder_test_t::shaping_error_t::rejected),
};
INSTANTIATE_TEST_SUITE_P(errors, retained_target_builder_failure_test_t, ValuesIn(construction_failure_cases),
    test_name_generator_t<construction_failure_case_t>{});

// every diagnostic that a stage throws
struct construction_exception_case_t
{
    char const* name;
    retained_target_builder_test_t::error_t error;
};

struct retained_target_builder_exception_test_t : retained_target_builder_test_t,
                                                  WithParamInterface<construction_exception_case_t>
{
    // throws the detail as the exception that its own component would
    static auto fail() -> target_builder_result_t
    {
        return std::visit(
            overloaded_t{
                [](admission_error_t error) { return target_builder_result_t{error}; },
                [](curve_error_t error) { return target_builder_result_t{error}; },
                [](input_shaping_error_t error) { return target_builder_result_t{error}; },
                [](shaping_error_t error) { return target_builder_result_t{error}; },
                [](auto const& detail) -> target_builder_result_t { throw diagnostic_exception_t{detail}; },
            },
            GetParam().error.detail);
    }
};

TEST_P(retained_target_builder_exception_test_t, diagnostic_is_preserved)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce([](auto const&...) { return fail(); });

    auto const result = create_sut()(curves);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

construction_exception_case_t const construction_exception_cases[] = {
    {"critical_point",
        {shaping::critical_point_error_t{
            shaping::critical_point_error_reason_t::nan, shaping::critical_point_origin_t::curve, 3}}},
    {"curve_evaluation",
        {shaping::curve_evaluation_diagnostic_t<float_t>{.reason = shaping::curve_evaluation_error_t::nan,
            .operation = shaping::curve_evaluation_operation_t::evaluation,
            .coordinate = 2.5}}},
    {"partition",
        {quadrature::partition_error_t<float_t>{
            .reason = quadrature::partition_error_reason_t::critical_points_not_increasing,
            .index = 4,
            .coordinate = 2.5}}},
    {"quadrature_rule",
        {quadrature::rule_error_t<float_t>{.reason = quadrature::rule_error_reason_t::result_not_finite,
            .operation = quadrature::rule_operation_t::average,
            .left = 1.5,
            .right = 2.5}}},
    {"adaptive",
        {quadrature::adaptive_error_t<float_t>{
            .reason = quadrature::adaptive_error_reason_t::area_sum_not_finite, .left = 1.5, .right = 2.5}}},
    {"antiderivative_cache",
        {quadrature::antiderivative_cache_error_t<float_t>{
            .reason = quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
            .left = 1.5,
            .right = 2.5}}},
    {"antiderivative",
        {quadrature::antiderivative_error_t<float_t>{
            .reason = quadrature::antiderivative_error_reason_t::mean_not_finite,
            .operation = quadrature::antiderivative_operation_t::mean,
            .coordinate = 2.5}}},
    {"target",
        {target::curve_target_error_t<float_t>{.reason = target::curve_target_error_reason_t::primal_not_finite,
            .operation = target::curve_target_operation_t::gain,
            .coordinate = 2.5}}},
};
INSTANTIATE_TEST_SUITE_P(errors, retained_target_builder_exception_test_t, ValuesIn(construction_exception_cases),
    test_name_generator_t<construction_exception_case_t>{});

TEST_F(retained_target_builder_test_t, unrelated_exception_propagates)
{
    EXPECT_CALL(mock_target_builder, call).WillOnce(Throw(std::runtime_error{"unrelated failure"}));
    EXPECT_THAT(
        [&] { static_cast<void>(create_sut()(curves)); }, ThrowsMessage<std::runtime_error>("unrelated failure"));
}

} // namespace
} // namespace crv::pipeline::configuration::construction
