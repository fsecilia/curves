// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "authored_curve_builder.hpp"
#include <crv/curves/domain.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <expected>
#include <gmock/gmock.h>
#include <stdexcept>
#include <tuple>

namespace crv::model::construction {
namespace {

struct authored_curve_builder_test_t : Test
{
    using scalar_t = float_t;
    using interpretation_t = curves::curve_interpretation_t;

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

    // The stages pass a level along, so that each one can be seen to receive what the last one produced. The config in
    // the type does the same for the concrete type. A stage that copied its input would not compile.
    template <typename config_t> struct curve_t
    {
        scalar_t level;

        explicit curve_t(scalar_t level) noexcept : level{level} {}
        curve_t(curve_t&&) = default;
    };

    // only this is evaluated, so only this needs to act as a curve
    template <typename config_t> struct input_shaped_curve_t
    {
        using scalar_t = authored_curve_builder_test_t::scalar_t;

        scalar_t level;

        explicit input_shaped_curve_t(scalar_t level) noexcept : level{level} {}
        input_shaped_curve_t(input_shaped_curve_t&&) = default;

        auto operator()(scalar_t) const noexcept -> scalar_t { return level; }
        auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return curves::input_domain_t<scalar_t>::full();
        }
    };

    template <typename config_t> struct shaped_curve_t
    {
        scalar_t level;

        explicit shaped_curve_t(scalar_t level) noexcept : level{level} {}
        shaped_curve_t(shaped_curve_t&&) = default;
    };

    struct mock_curve_admitter_t
    {
        virtual ~mock_curve_admitter_t() = default;
        MOCK_METHOD((std::expected<void, admission_error_t>), call, (curves_t const&), (const));
    };
    StrictMock<mock_curve_admitter_t> mock_curve_admitter;

    struct curve_admitter_t
    {
        using error_t = admission_error_t;
        mock_curve_admitter_t* mock;

        auto operator()(curves_t const& curves) const -> std::expected<void, error_t> { return mock->call(curves); }
    };

    struct mock_curve_factory_t
    {
        virtual ~mock_curve_factory_t() = default;
        MOCK_METHOD((std::expected<scalar_t, curve_error_t>), call, (void const* config), (const));
    };
    StrictMock<mock_curve_factory_t> mock_curve_factory;

    // erases the type of the config, so one expectation can name any curve's config by its address
    struct curve_factory_t
    {
        using error_t = curve_error_t;
        mock_curve_factory_t* mock;

        template <typename config_t>
        auto operator()(config_t const& config) const -> std::expected<curve_t<config_t>, error_t>
        {
            return mock->call(&config).transform([](scalar_t level) { return curve_t<config_t>{level}; });
        }
    };

    struct mock_input_builder_t
    {
        virtual ~mock_input_builder_t() = default;
        MOCK_METHOD((std::expected<scalar_t, input_shaping_error_t>), call,
            (scalar_t level, common_curve_config_t const&), (const));
    };
    StrictMock<mock_input_builder_t> mock_input_builder;

    // accepts only the curve that the factory made, before its evaluation is checked
    struct input_builder_t
    {
        using error_t = input_shaping_error_t;
        mock_input_builder_t* mock;

        template <typename config_t>
        auto operator()(curve_t<config_t> curve, common_curve_config_t const& config) const
            -> std::expected<input_shaped_curve_t<config_t>, error_t>
        {
            return mock->call(curve.level, config).transform([](scalar_t level) {
                return input_shaped_curve_t<config_t>{level};
            });
        }
    };

    struct mock_output_builder_t
    {
        virtual ~mock_output_builder_t() = default;
        MOCK_METHOD((std::expected<scalar_t, shaping_error_t>), call,
            (scalar_t level, common_curve_config_t const&, scalar_t domain_end), (const));
    };
    StrictMock<mock_output_builder_t> mock_output_builder;

    // accepts only an input-shaped curve whose evaluation is checked
    struct output_builder_t
    {
        using error_t = shaping_error_t;
        mock_output_builder_t* mock;

        template <typename config_t>
        auto operator()(shaping::curve_evaluator_t<input_shaped_curve_t<config_t>> curve,
            common_curve_config_t const& config, scalar_t domain_end) const
            -> std::expected<shaped_curve_t<config_t>, error_t>
        {
            return mock->call(curve(scalar_t{0}), config, domain_end).transform([](scalar_t level) {
                return shaped_curve_t<config_t>{level};
            });
        }
    };

    using sut_t
        = authored_curve_builder_t<scalar_t, curve_admitter_t, curve_factory_t, input_builder_t, output_builder_t>;
    using error_t = sut_t::error_t;

    struct mock_consumer_t
    {
        virtual ~mock_consumer_t() = default;
        MOCK_METHOD(int_t, call, (std::size_t curve_index, scalar_t level, interpretation_t), ());
    };
    StrictMock<mock_consumer_t> mock_consumer;

    struct consumer_t
    {
        mock_consumer_t* mock;

        template <typename config_t>
        auto operator()(shaped_curve_t<config_t> curve, interpretation_t interpretation) -> int_t
        {
            return mock->call(tuple::index_v<config_t, curve_configs_t>, curve.level, interpretation);
        }
    };

    struct mock_failure_handler_t
    {
        virtual ~mock_failure_handler_t() = default;
        MOCK_METHOD(int_t, call, (error_t), ());
    };
    StrictMock<mock_failure_handler_t> mock_failure_handler;

    // accepts only the stages' own error types
    struct failure_handler_t
    {
        mock_failure_handler_t* mock;

        auto operator()(admission_error_t error) -> int_t { return mock->call(error); }
        auto operator()(curve_error_t error) -> int_t { return mock->call(error); }
        auto operator()(input_shaping_error_t error) -> int_t { return mock->call(error); }
        auto operator()(shaping_error_t error) -> int_t { return mock->call(error); }
    };

    static constexpr auto domain_end = scalar_t{11};
    static constexpr auto created_level = scalar_t{3};
    static constexpr auto input_shaped_level = scalar_t{7};
    static constexpr auto shaped_level = scalar_t{5};
    static constexpr auto consumed = int_t{17};
    static constexpr auto failed = int_t{19};

    curves_t curves;
    curve_config_t<curves::synchronous_config_t>& active = std::get<0>(curves.configs);
    sut_t const sut{
        .admit_curves = {&mock_curve_admitter},
        .create_curve = {&mock_curve_factory},
        .shape_input = {&mock_input_builder},
        .shape_curve = {&mock_output_builder},
    };

    auto build() -> int_t
    {
        return sut(curves, domain_end, consumer_t{&mock_consumer}, failure_handler_t{&mock_failure_handler});
    }

    auto expect_admitted() -> void
    {
        EXPECT_CALL(mock_curve_admitter, call(Ref(curves))).WillOnce(Return(std::expected<void, admission_error_t>{}));
    }
    auto expect_created() -> void { EXPECT_CALL(mock_curve_factory, call).WillOnce(Return(created_level)); }
    auto expect_input_shaped() -> void { EXPECT_CALL(mock_input_builder, call).WillOnce(Return(input_shaped_level)); }
    auto expect_shaped() -> void { EXPECT_CALL(mock_output_builder, call).WillOnce(Return(shaped_level)); }
};

//
// construction order; the strict mocks also prove that nothing else runs
//

TEST_F(authored_curve_builder_test_t, passes_each_product_to_the_next_stage)
{
    auto sequence = InSequence{};
    EXPECT_CALL(mock_curve_admitter, call(Ref(curves))).WillOnce(Return(std::expected<void, admission_error_t>{}));
    EXPECT_CALL(mock_curve_factory, call(&active.specific)).WillOnce(Return(created_level));
    EXPECT_CALL(mock_input_builder, call(created_level, Ref(active.common))).WillOnce(Return(input_shaped_level));
    EXPECT_CALL(mock_output_builder, call(input_shaped_level, Ref(active.common), domain_end))
        .WillOnce(Return(shaped_level));
    EXPECT_CALL(mock_consumer, call(_, shaped_level, _)).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

struct authored_curve_builder_interpretation_test_t : authored_curve_builder_test_t,
                                                      WithParamInterface<curves::curve_interpretation_t>
{};

TEST_P(authored_curve_builder_interpretation_test_t, passes_authored_interpretation_to_consumer)
{
    active.interpretation.value(GetParam());
    expect_admitted();
    expect_created();
    expect_input_shaped();
    expect_shaped();
    EXPECT_CALL(mock_consumer, call(_, _, GetParam())).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

INSTANTIATE_TEST_SUITE_P(interpretations, authored_curve_builder_interpretation_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

struct authored_curve_builder_selection_test_t : authored_curve_builder_test_t, WithParamInterface<curve_id_t>
{};

TEST_P(authored_curve_builder_selection_test_t, consumer_receives_concrete_type_of_active_curve)
{
    curves.active.value(GetParam());
    expect_admitted();
    expect_created();
    expect_input_shaped();
    expect_shaped();
    EXPECT_CALL(mock_consumer, call(static_cast<std::size_t>(GetParam()), _, _)).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

INSTANTIATE_TEST_SUITE_P(curves, authored_curve_builder_selection_test_t,
    Values(curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp));

// each stage reads the part of the config that belongs to it, and only from the active curve
TEST_F(authored_curve_builder_test_t, stages_receive_config_of_active_curve)
{
    curves.active.value(curve_id_t::saturating_ramp);
    auto const& config = std::get<3>(curves.configs);
    expect_admitted();
    EXPECT_CALL(mock_curve_factory, call(&config.specific)).WillOnce(Return(created_level));
    EXPECT_CALL(mock_input_builder, call(_, Ref(config.common))).WillOnce(Return(input_shaped_level));
    EXPECT_CALL(mock_output_builder, call(_, Ref(config.common), _)).WillOnce(Return(shaped_level));
    EXPECT_CALL(mock_consumer, call).WillOnce(Return(consumed));

    EXPECT_EQ(build(), consumed);
}

//
// failures; the strict mocks also prove that no later stage or consumer runs
//

TEST_F(authored_curve_builder_test_t, admission_failure_stops_before_curve_creation)
{
    EXPECT_CALL(mock_curve_admitter, call).WillOnce(Return(std::unexpected{admission_error_t::rejected}));
    EXPECT_CALL(mock_failure_handler, call(error_t{admission_error_t::rejected})).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

// an invalid id would have no config to visit
TEST_F(authored_curve_builder_test_t, admission_failure_stops_before_curve_dispatch)
{
    curves.active.value(static_cast<curve_id_t>(99));
    EXPECT_CALL(mock_curve_admitter, call).WillOnce(Return(std::unexpected{admission_error_t::rejected}));
    EXPECT_CALL(mock_failure_handler, call).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

TEST_F(authored_curve_builder_test_t, curve_failure_stops_before_input_shaping)
{
    expect_admitted();
    EXPECT_CALL(mock_curve_factory, call).WillOnce(Return(std::unexpected{curve_error_t::rejected}));
    EXPECT_CALL(mock_failure_handler, call(error_t{curve_error_t::rejected})).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

TEST_F(authored_curve_builder_test_t, input_shaping_failure_stops_before_output_shaping)
{
    expect_admitted();
    expect_created();
    EXPECT_CALL(mock_input_builder, call).WillOnce(Return(std::unexpected{input_shaping_error_t::rejected}));
    EXPECT_CALL(mock_failure_handler, call(error_t{input_shaping_error_t::rejected})).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

TEST_F(authored_curve_builder_test_t, shaping_failure_stops_before_consumer)
{
    expect_admitted();
    expect_created();
    expect_input_shaped();
    EXPECT_CALL(mock_output_builder, call).WillOnce(Return(std::unexpected{shaping_error_t::rejected}));
    EXPECT_CALL(mock_failure_handler, call(error_t{shaping_error_t::rejected})).WillOnce(Return(failed));

    EXPECT_EQ(build(), failed);
}

TEST_F(authored_curve_builder_test_t, failure_continuation_can_accept_any_error_as_one_type)
{
    expect_admitted();
    expect_created();
    expect_input_shaped();
    EXPECT_CALL(mock_output_builder, call).WillOnce(Return(std::unexpected{shaping_error_t::rejected}));

    auto const result = sut(
        curves, domain_end, [](auto&&, interpretation_t) { return std::optional<error_t>{}; },
        [](error_t const& error) { return std::optional{error}; });

    EXPECT_EQ(result, error_t{shaping_error_t::rejected});
}

//
// exceptions
//

TEST_F(authored_curve_builder_test_t, evaluation_failure_during_shaping_reaches_caller_without_a_continuation)
{
    using diagnostic_t = shaping::curve_evaluation_diagnostic_t<scalar_t>;
    auto const error = diagnostic_t{
        .reason = shaping::curve_evaluation_error_t::nan,
        .operation = shaping::curve_evaluation_operation_t::evaluation,
        .coordinate = domain_end,
    };
    expect_admitted();
    expect_created();
    expect_input_shaped();
    EXPECT_CALL(mock_output_builder, call).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([this] { static_cast<void>(build()); }, throws_diagnostic<diagnostic_t>(error));
}

TEST_F(authored_curve_builder_test_t, consumer_exception_is_not_reported_as_a_construction_failure)
{
    expect_admitted();
    expect_created();
    expect_input_shaped();
    expect_shaped();
    EXPECT_CALL(mock_consumer, call).WillOnce(Throw(std::runtime_error{"consumer failure"}));

    EXPECT_THAT([this] { static_cast<void>(build()); }, ThrowsMessage<std::runtime_error>("consumer failure"));
}

} // namespace
} // namespace crv::model::construction
