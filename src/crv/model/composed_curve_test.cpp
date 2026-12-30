// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "composed_curve.hpp"
#include <crv/test/test.hpp>
#include <functional>
#include <gmock/gmock.h>

namespace crv::model {
namespace {

struct composed_curve_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    template <typename config_t>
    using evaluated_curve_t = shaping::curve_evaluator_t<typename config_t::template curve_t<scalar_t>>;

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_curve_t> mock_first_curve;
    StrictMock<mock_curve_t> mock_second_curve;

    // provides two distinct variant alternatives with the same evaluation interface
    template <bool> struct curve_adapter_t
    {
        mock_curve_t* mock;

        auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
    };

    using variant_t = std::variant<curve_adapter_t<false>, curve_adapter_t<true>>;
    composed_curve_t<variant_t> const first_curve{curve_adapter_t<false>{&mock_first_curve}};
    composed_curve_t<variant_t> const second_curve{curve_adapter_t<true>{&mock_second_curve}};

    struct foreign_error_t final
    {
        int_t value;
    };

    static_assert(composed_curve_t{std::variant<std::identity>{}}(scalar_t{3}) == scalar_t{3});
};

TEST_F(composed_curve_test_t, scalar_evaluation_forwards_to_selected_alternative)
{
    EXPECT_CALL(mock_first_curve, scalar(3.0)).WillOnce(Return(5.0));
    EXPECT_EQ(first_curve(3.0), 5.0);
}

TEST_F(composed_curve_test_t, jet_evaluation_forwards_to_selected_alternative)
{
    auto const input = jet_t{3.0, 5.0};
    auto const output = jet_t{7.0, 11.0};
    EXPECT_CALL(mock_second_curve, jet(input)).WillOnce(Return(output));
    EXPECT_EQ(second_curve(input), output);
}

TEST_F(composed_curve_test_t, scalar_evaluation_preserves_foreign_exception_and_allows_retry)
{
    InSequence sequence;
    auto const error = foreign_error_t{17};
    EXPECT_CALL(mock_second_curve, scalar(3.0)).WillOnce(Throw(error));
    EXPECT_CALL(mock_second_curve, scalar(5.0)).WillOnce(Return(7.0));

    try
    {
        static_cast<void>(second_curve(3.0));
        FAIL() << "expected foreign_error_t";
    }
    catch (foreign_error_t const& actual)
    {
        EXPECT_EQ(actual.value, error.value);
    }

    EXPECT_EQ(second_curve(5.0), 7.0);
}

TEST_F(composed_curve_test_t, jet_evaluation_preserves_foreign_exception_and_allows_retry)
{
    InSequence sequence;
    auto const error = foreign_error_t{19};
    auto const input = jet_t{3.0, 5.0};
    auto const output = jet_t{7.0, 11.0};
    EXPECT_CALL(mock_first_curve, jet(input)).WillOnce(Throw(error));
    EXPECT_CALL(mock_first_curve, jet(input)).WillOnce(Return(output));

    try
    {
        static_cast<void>(first_curve(input));
        FAIL() << "expected foreign_error_t";
    }
    catch (foreign_error_t const& actual)
    {
        EXPECT_EQ(actual.value, error.value);
    }

    EXPECT_EQ(first_curve(input), output);
}

TEST_F(composed_curve_test_t, synchronous_construction_retains_curve_evaluator)
{
    auto const curve = create_composed_curve<scalar_t>(curves::synchronous_config_t{}).value();
    EXPECT_TRUE(std::holds_alternative<evaluated_curve_t<curves::synchronous_config_t>>(curve.variant));
}

TEST_F(composed_curve_test_t, log_normal_construction_retains_curve_evaluator)
{
    auto const curve = create_composed_curve<scalar_t>(curves::log_normal_config_t{}).value();
    EXPECT_TRUE(std::holds_alternative<evaluated_curve_t<curves::log_normal_config_t>>(curve.variant));
}

TEST_F(composed_curve_test_t, smooth_gain_construction_retains_curve_evaluator)
{
    auto const curve = create_composed_curve<scalar_t>(curves::smooth_gain_config_t{}).value();
    EXPECT_TRUE(std::holds_alternative<evaluated_curve_t<curves::smooth_gain_config_t>>(curve.variant));
}

TEST_F(composed_curve_test_t, saturating_ramp_construction_retains_curve_evaluator)
{
    auto const curve = create_composed_curve<scalar_t>(curves::saturating_ramp_config_t{}).value();
    EXPECT_TRUE(std::holds_alternative<evaluated_curve_t<curves::saturating_ramp_config_t>>(curve.variant));
}

TEST_F(composed_curve_test_t, authored_curve_error_is_preserved)
{
    auto config = curves::saturating_ramp_config_t{};
    config.limit.value(config.baseline.value());

    auto const curve = create_composed_curve<scalar_t>(config);

    ASSERT_FALSE(curve);
    EXPECT_EQ(curve.error(), authored_curve_error_t{curves::saturating_ramp_error_t::limit_not_above_baseline});
}

} // namespace
} // namespace crv::model
