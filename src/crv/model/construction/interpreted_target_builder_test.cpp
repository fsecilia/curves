// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "interpreted_target_builder.hpp"
#include <crv/overloaded.hpp>
#include <crv/shaping/critical_point_error.hpp>
#include <crv/shaping/curve_evaluator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <memory>
#include <stdexcept>
#include <variant>

namespace crv::model::construction {
namespace {

struct interpreted_target_builder_test_t : Test
{
    using scalar_t = float_t;
    using interpretation_t = curves::curve_interpretation_t;
    using integration_report_t = construction::integration_report_t<scalar_t>;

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

    // The stages pass a level along, so that each one can be seen to receive what the last one produced. Every product
    // can only be moved, so a stage that copied its input would not compile.
    struct curve_t
    {
        scalar_t level;

        explicit curve_t(scalar_t level) noexcept : level{level} {}
        curve_t(curve_t&&) = default;
    };

    struct gain_target_t
    {
        scalar_t level;

        explicit gain_target_t(scalar_t level) noexcept : level{level} {}
        gain_target_t(gain_target_t&&) = default;
    };

    struct sensitivity_target_t
    {
        scalar_t level;
        scalar_t first_query;

        sensitivity_target_t(scalar_t level, scalar_t first_query) noexcept : level{level}, first_query{first_query} {}
        sensitivity_target_t(sensitivity_target_t&&) = default;
    };

    // what the curve builder does, by whichever continuation it chooses
    struct built_curve_t
    {
        scalar_t level;
        interpretation_t interpretation;
    };
    using curve_result_t
        = std::variant<built_curve_t, admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;

    struct mock_curve_builder_t
    {
        virtual ~mock_curve_builder_t() = default;
        MOCK_METHOD(curve_result_t, call, (curves_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_curve_builder_t> mock_curve_builder;

    // passes the mock's result to the continuation for its type
    struct curve_builder_t
    {
        using admission_error_t = interpreted_target_builder_test_t::admission_error_t;
        using curve_error_t = interpreted_target_builder_test_t::curve_error_t;
        using input_shaping_error_t = interpreted_target_builder_test_t::input_shaping_error_t;
        using shaping_error_t = interpreted_target_builder_test_t::shaping_error_t;
        using error_t = std::variant<admission_error_t, curve_error_t, input_shaping_error_t, shaping_error_t>;

        mock_curve_builder_t* mock;

        auto operator()(curves_t const& curves, scalar_t domain_end, auto&& consume, auto&& fail) const
        {
            return std::visit(
                overloaded_t{
                    [&](built_curve_t built) { return consume(curve_t{built.level}, built.interpretation); },
                    [&](auto error) { return fail(error); },
                },
                mock->call(curves, domain_end));
        }
    };

    struct critical_points_t
    {
        std::vector<scalar_t> all;
        std::vector<scalar_t> integration;
    };

    struct mock_critical_point_builder_t
    {
        virtual ~mock_critical_point_builder_t() = default;
        MOCK_METHOD(critical_points_t, call, (scalar_t level, scalar_t domain_end), (const));
    };
    StrictMock<mock_critical_point_builder_t> mock_critical_point_builder;

    struct critical_point_builder_t
    {
        mock_critical_point_builder_t* mock;

        auto operator()(curve_t const& curve, scalar_t domain_end) const -> critical_points_t
        {
            return mock->call(curve.level, domain_end);
        }
    };

    struct mock_gain_target_builder_t
    {
        virtual ~mock_gain_target_builder_t() = default;
        MOCK_METHOD(scalar_t, call, (scalar_t level), (const));
    };
    StrictMock<mock_gain_target_builder_t> mock_gain_target_builder;

    struct gain_target_builder_t
    {
        mock_gain_target_builder_t* mock;

        auto operator()(curve_t curve) const -> gain_target_t { return gain_target_t{mock->call(curve.level)}; }
    };

    struct sensitivity_result_t
    {
        sensitivity_target_t target;
        scalar_t achieved_error;
        scalar_t max_error;
        bool refinement_limited;
        std::optional<quadrature::mean_error_t<scalar_t>> limited_gain_error;
    };

    // describes a sensitivity result by its level, since the mock cannot copy a target
    struct integrated_level_t
    {
        scalar_t level;
        integration_report_t report;
        scalar_t first_query = 0;
    };

    struct mock_sensitivity_target_builder_t
    {
        virtual ~mock_sensitivity_target_builder_t() = default;
        MOCK_METHOD(integrated_level_t, call,
            (scalar_t level, scalar_t domain_end, std::vector<scalar_t> const& partition), (const));
    };
    StrictMock<mock_sensitivity_target_builder_t> mock_sensitivity_target_builder;

    struct sensitivity_target_builder_t
    {
        mock_sensitivity_target_builder_t* mock;

        auto operator()(curve_t curve, scalar_t domain_end, std::vector<scalar_t> const& partition) const
            -> sensitivity_result_t
        {
            auto const [level, report, first_query] = mock->call(curve.level, domain_end, partition);
            return {
                .target = sensitivity_target_t{level, first_query},
                .achieved_error = report.achieved_error,
                .max_error = report.max_error,
                .refinement_limited = report.refinement_limited,
                .limited_gain_error = report.limited_gain_error,
            };
        }
    };

    using sut_t = interpreted_target_builder_t<scalar_t, curve_builder_t, critical_point_builder_t,
        gain_target_builder_t, sensitivity_target_builder_t>;
    using error_t = sut_t::error_t;
    template <typename target_t> using product_t = interpreted_target_t<target_t, scalar_t>;

    // names the type of target by the interpretation that it came from
    struct mock_consumer_t
    {
        virtual ~mock_consumer_t() = default;
        MOCK_METHOD(int_t, call,
            (interpretation_t, scalar_t level, scalar_t domain_end, std::vector<scalar_t> const& critical_points,
                std::optional<integration_report_t> integration),
            ());
    };
    StrictMock<mock_consumer_t> mock_consumer;

    struct consumer_t
    {
        mock_consumer_t* mock;

        auto operator()(product_t<gain_target_t> product) -> int_t { return call(interpretation_t::gain, product); }
        auto operator()(product_t<sensitivity_target_t> product) -> int_t
        {
            return call(interpretation_t::sensitivity, product);
        }

    private:
        auto call(interpretation_t interpretation, auto const& product) -> int_t
        {
            return mock->call(
                interpretation, product.target.level, product.domain_end, product.critical_points, product.integration);
        }
    };

    struct mock_failure_handler_t
    {
        virtual ~mock_failure_handler_t() = default;
        MOCK_METHOD(int_t, call, (error_t), ());
    };
    StrictMock<mock_failure_handler_t> mock_failure_handler;

    // accepts only the curve builder's own error types
    struct failure_handler_t
    {
        mock_failure_handler_t* mock;

        auto operator()(admission_error_t error) -> int_t { return mock->call(error); }
        auto operator()(curve_error_t error) -> int_t { return mock->call(error); }
        auto operator()(input_shaping_error_t error) -> int_t { return mock->call(error); }
        auto operator()(shaping_error_t error) -> int_t { return mock->call(error); }
    };

    static constexpr auto domain_end = scalar_t{11};
    static constexpr auto shaped_level = scalar_t{3};
    static constexpr auto target_level = scalar_t{5};
    static constexpr auto consumed = int_t{17};
    static constexpr auto failed = int_t{19};

    // neither list can stand in for the other
    std::vector<scalar_t> const all_points{1.25, 2, 3};
    std::vector<scalar_t> const integration_partition{1.25, 3};

    curves_t curves;
    interpretation_t interpretation = interpretation_t::sensitivity;
    sut_t const sut{
        .build_curve = {&mock_curve_builder},
        .build_critical_points = {&mock_critical_point_builder},
        .build_gain_target = {&mock_gain_target_builder},
        .build_sensitivity_target = {&mock_sensitivity_target_builder},
    };

    auto build() -> int_t
    {
        return sut(curves, domain_end, consumer_t{&mock_consumer}, failure_handler_t{&mock_failure_handler});
    }

    auto expect_curve() -> void
    {
        EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(built_curve_t{shaped_level, interpretation}));
    }
    auto expect_critical_points() -> void
    {
        EXPECT_CALL(mock_critical_point_builder, call)
            .WillOnce(Return(critical_points_t{all_points, integration_partition}));
    }
    auto expect_target() -> void
    {
        if (interpretation == interpretation_t::gain)
        {
            EXPECT_CALL(mock_gain_target_builder, call).WillOnce(Return(target_level));
        }
        else
        {
            EXPECT_CALL(mock_sensitivity_target_builder, call)
                .WillOnce(Return(integrated_level_t{.level = target_level, .report = {}}));
        }
    }
};

//
// construction order; the strict mocks also prove that nothing else runs
//

TEST_F(interpreted_target_builder_test_t, passes_each_gain_product_to_the_next_stage)
{
    auto sequence = InSequence{};
    EXPECT_CALL(mock_curve_builder, call(Ref(curves), domain_end))
        .WillOnce(Return(built_curve_t{shaped_level, interpretation_t::gain}));
    EXPECT_CALL(mock_critical_point_builder, call(shaped_level, domain_end))
        .WillOnce(Return(critical_points_t{all_points, integration_partition}));
    EXPECT_CALL(mock_gain_target_builder, call(shaped_level)).WillOnce(Return(target_level));
    EXPECT_CALL(mock_consumer, call(interpretation_t::gain, target_level, domain_end, all_points, Eq(std::nullopt)))
        .WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

TEST_F(interpreted_target_builder_test_t, passes_each_sensitivity_product_to_the_next_stage)
{
    auto const report = integration_report_t{
        .achieved_error = 0.5,
        .max_error = 0.25,
        .refinement_limited = true,
        .limited_gain_error = quadrature::mean_error_t<scalar_t>{.error = 0.125, .coordinate = 7},
    };
    auto sequence = InSequence{};
    EXPECT_CALL(mock_curve_builder, call(Ref(curves), domain_end))
        .WillOnce(Return(built_curve_t{shaped_level, interpretation_t::sensitivity}));
    EXPECT_CALL(mock_critical_point_builder, call(shaped_level, domain_end))
        .WillOnce(Return(critical_points_t{all_points, integration_partition}));
    EXPECT_CALL(mock_sensitivity_target_builder, call(shaped_level, domain_end, integration_partition))
        .WillOnce(Return(integrated_level_t{.level = target_level, .report = report}));
    EXPECT_CALL(
        mock_consumer, call(interpretation_t::sensitivity, target_level, domain_end, all_points, Optional(report)))
        .WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

// a sensitivity that settled still says how accurate it is
TEST_F(interpreted_target_builder_test_t, reports_integration_that_settled)
{
    auto const report = integration_report_t{.achieved_error = 0.5, .max_error = 0.25};
    expect_curve();
    expect_critical_points();
    EXPECT_CALL(mock_sensitivity_target_builder, call)
        .WillOnce(Return(integrated_level_t{.level = target_level, .report = report}));
    EXPECT_CALL(mock_consumer, call(_, _, _, _, Optional(report))).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

// the config says otherwise, but the curve builder is what read it
TEST_F(interpreted_target_builder_test_t, interprets_curve_as_its_builder_says)
{
    std::get<0>(curves.configs).interpretation.value(interpretation_t::sensitivity);
    interpretation = interpretation_t::gain;
    expect_curve();
    expect_critical_points();
    expect_target();
    EXPECT_CALL(mock_consumer, call(interpretation_t::gain, _, _, _, _)).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

//
// first query
//

struct interpreted_target_builder_first_query_test_t : interpreted_target_builder_test_t
{
    auto build_first_query() -> std::optional<scalar_t>
    {
        return sut(
            curves, domain_end, [](auto const& product) { return std::optional{product.first_query}; },
            [](auto) { return std::optional<scalar_t>{}; });
    }
};

TEST_F(interpreted_target_builder_first_query_test_t, sensitivity_product_has_first_query_of_its_target)
{
    static constexpr auto first_query = scalar_t{0.125};
    expect_curve();
    expect_critical_points();
    EXPECT_CALL(mock_sensitivity_target_builder, call)
        .WillOnce(Return(integrated_level_t{.level = target_level, .report = {}, .first_query = first_query}));

    EXPECT_EQ(build_first_query(), first_query);
}

TEST_F(interpreted_target_builder_first_query_test_t, gain_product_has_no_first_query)
{
    interpretation = interpretation_t::gain;
    expect_curve();
    expect_critical_points();
    expect_target();

    EXPECT_EQ(build_first_query(), 0);
}

//
// ownership
//

TEST_F(interpreted_target_builder_test_t, consumer_can_keep_the_product)
{
    interpretation = interpretation_t::gain;
    expect_curve();
    expect_critical_points();
    expect_target();

    using retained_t = std::unique_ptr<product_t<gain_target_t>>;
    auto const retained = sut(curves, domain_end,
        overloaded_t{
            [](product_t<gain_target_t> product) {
                return std::make_unique<product_t<gain_target_t>>(std::move(product));
            },
            [](product_t<sensitivity_target_t>) { return retained_t{}; },
        },
        [](auto) { return retained_t{}; });

    ASSERT_TRUE(retained);
    EXPECT_EQ(retained->target.level, target_level);
    EXPECT_EQ(retained->critical_points, all_points);
}

//
// failures; the strict mocks also prove that no later stage or consumer runs
//

struct interpreted_target_builder_curve_failure_test_t : interpreted_target_builder_test_t,
                                                         WithParamInterface<interpreted_target_builder_test_t::error_t>
{};

TEST_P(interpreted_target_builder_curve_failure_test_t, stops_before_critical_points)
{
    auto const result = std::visit([](auto error) { return curve_result_t{error}; }, GetParam());
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(result));
    EXPECT_CALL(mock_failure_handler, call(GetParam())).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

INSTANTIATE_TEST_SUITE_P(errors, interpreted_target_builder_curve_failure_test_t,
    Values(interpreted_target_builder_test_t::admission_error_t::rejected,
        interpreted_target_builder_test_t::curve_error_t::rejected,
        interpreted_target_builder_test_t::input_shaping_error_t::rejected,
        interpreted_target_builder_test_t::shaping_error_t::rejected));

TEST_F(interpreted_target_builder_test_t, failure_continuation_can_accept_any_error_as_one_type)
{
    EXPECT_CALL(mock_curve_builder, call).WillOnce(Return(shaping_error_t::rejected));

    auto const result = sut(
        curves, domain_end, [](auto&&) { return std::optional<error_t>{}; },
        [](error_t const& error) { return std::optional{error}; });

    EXPECT_EQ(result, error_t{shaping_error_t::rejected});
}

//
// exceptions; each stage has its own diagnostic, and the strict mocks prove that neither continuation runs
//

struct interpreted_target_builder_exception_test_t : interpreted_target_builder_test_t,
                                                     WithParamInterface<curves::curve_interpretation_t>
{
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;

    static constexpr auto evaluation_error = evaluation_diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = domain_end,
    };

    auto SetUp() -> void override { interpretation = GetParam(); }
};

TEST_P(interpreted_target_builder_exception_test_t, curve_evaluation_failure_stops_before_critical_points)
{
    EXPECT_CALL(mock_curve_builder, call).WillOnce(throw_diagnostic_t{evaluation_error});

    EXPECT_THAT([this] { static_cast<void>(build()); }, throws_diagnostic<evaluation_diagnostic_t>(evaluation_error));
}

TEST_P(interpreted_target_builder_exception_test_t, critical_point_failure_stops_before_target)
{
    auto const error = shaping::critical_point_error_t{
        shaping::critical_point_error_reason_t::nan, shaping::critical_point_origin_t::curve, 3};
    expect_curve();
    EXPECT_CALL(mock_critical_point_builder, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([this] { static_cast<void>(build()); }, throws_diagnostic<shaping::critical_point_error_t>(error));
}

TEST_P(interpreted_target_builder_exception_test_t, target_failure_stops_before_consumer)
{
    expect_curve();
    expect_critical_points();
    if (interpretation == interpretation_t::gain)
    {
        EXPECT_CALL(mock_gain_target_builder, call).WillOnce(throw_diagnostic_t{evaluation_error});
    }
    else EXPECT_CALL(mock_sensitivity_target_builder, call).WillOnce(throw_diagnostic_t{evaluation_error});

    EXPECT_THAT([this] { static_cast<void>(build()); }, throws_diagnostic<evaluation_diagnostic_t>(evaluation_error));
}

TEST_P(interpreted_target_builder_exception_test_t, consumer_exception_is_not_reported_as_a_construction_failure)
{
    expect_curve();
    expect_critical_points();
    expect_target();
    EXPECT_CALL(mock_consumer, call).WillOnce(Throw(std::runtime_error{"consumer failure"}));

    EXPECT_THAT([this] { static_cast<void>(build()); }, ThrowsMessage<std::runtime_error>("consumer failure"));
}

INSTANTIATE_TEST_SUITE_P(interpretations, interpreted_target_builder_exception_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

} // namespace
} // namespace crv::model::construction
