// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "trace_sampler.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>

namespace crv::target {
namespace {

struct trace_sampler_test_t : Test
{
    using scalar_t = float_t;
    using limits_t = std::numeric_limits<scalar_t>;
    using sut_t = trace_sampler_t<scalar_t>;
    using sample_t = sut_t::sample_t;
    using samples_t = std::vector<sample_t>;
    using response_t = target_response_t<scalar_t>;
    using coordinate_error_t = trace_coordinate_error_t<scalar_t>;
    using reason_t = trace_coordinate_error_reason_t;
    using target_error_t = curve_target_error_t<scalar_t>;

    struct mock_target_t
    {
        virtual ~mock_target_t() = default;
        MOCK_METHOD(response_t, response, (scalar_t), (const));
    };
    StrictMock<mock_target_t> mock_target;

    // cannot be copied, so sampling can only borrow it
    struct target_t
    {
        mock_target_t* mock;

        explicit target_t(mock_target_t* mock) noexcept : mock{mock} {}
        target_t(target_t const&) = delete;

        auto response(scalar_t x) const -> response_t { return mock->response(x); }
    };
    target_t const target{&mock_target};

    static constexpr auto domain_end = scalar_t{11};

    sut_t const sut{};

    auto sample(std::vector<scalar_t> const& coordinates) const -> samples_t
    {
        return sut(target, domain_end, coordinates);
    }
};

TEST_F(trace_sampler_test_t, empty_batch_evaluates_nothing)
{
    EXPECT_THAT(sample({}), IsEmpty());
}

TEST_F(trace_sampler_test_t, derives_elasticity_from_one_response)
{
    EXPECT_CALL(mock_target, response(3)).WillOnce(Return(response_t{.gain = 4, .differential_sensitivity = 6}));

    EXPECT_EQ(
        sample({3}), (samples_t{{.gain = 4, .differential_sensitivity = 6, .transfer_elasticity = scalar_t{1.5}}}));
}

// descending, repeated, and with the origin last
TEST_F(trace_sampler_test_t, samples_follow_coordinates_in_any_order)
{
    auto sequence = InSequence{};
    EXPECT_CALL(mock_target, response(7)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 2}));
    EXPECT_CALL(mock_target, response(2)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 3}));
    EXPECT_CALL(mock_target, response(2)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 4}));
    EXPECT_CALL(mock_target, response(0)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 5}));

    EXPECT_THAT(sample({7, 2, 2, 0}),
        ElementsAre(Field(&sample_t::differential_sensitivity, 2), Field(&sample_t::differential_sensitivity, 3),
            Field(&sample_t::differential_sensitivity, 4), Field(&sample_t::differential_sensitivity, 5)));
}

TEST_F(trace_sampler_test_t, accepts_both_ends_of_domain)
{
    EXPECT_CALL(mock_target, response(0)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 1}));
    EXPECT_CALL(mock_target, response(domain_end))
        .WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 1}));

    EXPECT_THAT(sample({0, domain_end}), SizeIs(2));
}

//
// elasticity
//

struct elasticity_case_t
{
    char const* name;
    trace_sampler_test_t::response_t response;
    std::optional<float_t> expected;
};

struct trace_sampler_elasticity_test_t : trace_sampler_test_t, WithParamInterface<elasticity_case_t>
{};

// the traces that are defined are kept whether or not the elasticity is
TEST_P(trace_sampler_elasticity_test_t, is_present_only_where_defined)
{
    auto const& response = GetParam().response;
    EXPECT_CALL(mock_target, response(3)).WillOnce(Return(response));

    EXPECT_EQ(sample({3}),
        (samples_t{{.gain = response.gain,
            .differential_sensitivity = response.differential_sensitivity,
            .transfer_elasticity = GetParam().expected}}));
}

elasticity_case_t const elasticity_cases[] = {
    {"overshoot", {2, 5}, 2.5},
    {"negative_slope", {2, -5}, -2.5},
    {"zero_slope", {2, 0}, 0.0},
    {"equal_limits", {0.1, 0.1}, 1.0},
    {"smallest_gain", {std::numeric_limits<float_t>::denorm_min(), std::numeric_limits<float_t>::denorm_min()}, 1.0},
    {"zero_gain", {0, 5}, std::nullopt},
    {"zero_gain_and_slope", {0, 0}, std::nullopt},
    {"negative_zero_gain", {-0.0, 5}, std::nullopt},
    {"gain_rounded_below_zero", {-1e-17, -1e-17}, std::nullopt},
    {"overflowing_quotient", {std::numeric_limits<float_t>::denorm_min(), 1}, std::nullopt},
};
INSTANTIATE_TEST_SUITE_P(
    responses, trace_sampler_elasticity_test_t, ValuesIn(elasticity_cases), test_name_generator_t<elasticity_case_t>{});

//
// failures; the strict mock also proves that nothing after the failure is evaluated
//

struct outside_domain_case_t
{
    char const* name;
    float_t coordinate;
    trace_coordinate_error_reason_t reason;
};

struct trace_sampler_outside_domain_test_t : trace_sampler_test_t, WithParamInterface<outside_domain_case_t>
{};

TEST_P(trace_sampler_outside_domain_test_t, coordinate_is_rejected_before_evaluation)
{
    EXPECT_THAT([&] { static_cast<void>(sample({GetParam().coordinate, 1})); },
        throws_diagnostic<coordinate_error_t>(AllOf(Field(&coordinate_error_t::reason, GetParam().reason),
            Field(&coordinate_error_t::coordinate, NanSensitiveDoubleEq(GetParam().coordinate)),
            Field(&coordinate_error_t::domain_end, domain_end))));
}

outside_domain_case_t const outside_domain_cases[] = {
    {"nan", std::numeric_limits<float_t>::quiet_NaN(), trace_coordinate_error_reason_t::not_finite},
    {"positive_infinity", std::numeric_limits<float_t>::infinity(), trace_coordinate_error_reason_t::not_finite},
    {"negative_infinity", -std::numeric_limits<float_t>::infinity(), trace_coordinate_error_reason_t::not_finite},
    {"negative", -std::numeric_limits<float_t>::denorm_min(), trace_coordinate_error_reason_t::outside_domain},
    {"just_past_end", 0x1.6000000000001p3, trace_coordinate_error_reason_t::outside_domain},
};
INSTANTIATE_TEST_SUITE_P(coordinates, trace_sampler_outside_domain_test_t, ValuesIn(outside_domain_cases),
    test_name_generator_t<outside_domain_case_t>{});

TEST_F(trace_sampler_test_t, rejected_coordinate_ends_batch_after_earlier_samples)
{
    EXPECT_CALL(mock_target, response(1)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 1}));

    EXPECT_THAT([&] { static_cast<void>(sample({1, 12, 2})); },
        throws_diagnostic<coordinate_error_t>(
            coordinate_error_t{.reason = reason_t::outside_domain, .coordinate = 12, .domain_end = domain_end}));
}

TEST_F(trace_sampler_test_t, evaluation_failure_ends_batch_unchanged)
{
    auto const error = target_error_t{.reason = curve_target_error_reason_t::tangent_not_finite,
        .operation = curve_target_operation_t::transfer_jet,
        .coordinate = 2};
    EXPECT_CALL(mock_target, response(1)).WillOnce(Return(response_t{.gain = 1, .differential_sensitivity = 1}));
    EXPECT_CALL(mock_target, response(2)).WillOnce(throw_diagnostic_t{error});

    EXPECT_THAT([&] { static_cast<void>(sample({1, 2, 3})); }, throws_diagnostic<target_error_t>(error));
}

TEST_F(trace_sampler_test_t, message_describes_rejected_coordinate)
{
    EXPECT_THAT([&] { static_cast<void>(sample({12})); },
        ThrowsMessage<std::exception>("trace coordinate 12 rejected: outside_domain [0, 11]"));
}

} // namespace
} // namespace crv::target
