// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "interval.hpp"
#include <crv/spline/construction/error.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <expected>
#include <gmock/gmock.h>
#include <limits>
#include <queue>
#include <vector>

namespace crv::spline {
namespace {

using scalar_t = float_t;
using jet_t = jet_t<scalar_t>;

namespace interval_priority_less_tests {

using x_t = fixed_t<int_t, 0>;

struct subdomain_t
{
    using scalar_t = float_t;
    x_t left_x;
};

using segment_t = int_t;
using sut_t = interval_t<subdomain_t, segment_t>;

constexpr auto construct_sut(scalar_t weighted_error, x_t left_x) noexcept -> sut_t
{
    auto result = sut_t{};
    result.subdomain.left_x = left_x;
    result.approximation.emplace();
    result.approximation->residual.weighted_error = weighted_error;
    return result;
}

constexpr auto sut = interval_priority_less_t{};

static_assert(sut(construct_sut(0.0, x_t{100}), construct_sut(1.0, x_t{0})));
static_assert(sut(construct_sut(5.0, x_t{1}), construct_sut(5.0, x_t{2})));
static_assert(!sut(construct_sut(5.0, x_t{2}), construct_sut(5.0, x_t{1})));

constexpr auto construct_required(x_t left_x) noexcept -> sut_t
{
    auto result = sut_t{};
    result.subdomain.left_x = left_x;
    return result;
}

static_assert(sut(construct_sut(100.0, x_t{0}), construct_required(x_t{1})));
static_assert(!sut(construct_required(x_t{1}), construct_sut(100.0, x_t{0})));

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

TEST(spline_interval_priority_less, death_by_nonfinite_weighted_error)
{
    auto const nan = std::numeric_limits<scalar_t>::quiet_NaN();
    EXPECT_DEBUG_DEATH(sut(construct_sut(nan, x_t{0}), construct_sut(0.0, x_t{0})), "isfinite");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace interval_priority_less_tests

namespace interval_factory_tests {

struct spline_interval_factory_test_t : Test
{
    using x_t = fixed_t<int64_t, 2>;
    using y_t = fixed_t<int64_t, 2>;
    using subdomain_t = spline::subdomain_t<scalar_t, x_t>;
    using function_sample_t = subdomain_t::function_sample_t;
    using cubic_t = cubic_t<scalar_t>;

    struct unpacked_segment_t
    {
        int_t id;
        constexpr auto operator==(unpacked_segment_t const&) const noexcept -> bool = default;
    };

    struct mock_segment_t
    {
        virtual ~mock_segment_t() = default;
        MOCK_METHOD(y_t, evaluate, (x_t x, x_t x0), (const, noexcept));
    };
    StrictMock<mock_segment_t> mock_segment;

    struct segment_t
    {
        using y_t = spline_interval_factory_test_t::y_t;

        unpacked_segment_t unpacked;
        cubic_t cubic;
        scalar_t left_endpoint_derivative;
        x_t width;
        x_t x0;
        y_t anchor;
        mock_segment_t* mock;

        constexpr auto unpacked_segment() const noexcept -> unpacked_segment_t { return unpacked; }

        auto operator()(x_t x, x_t x0) const noexcept -> y_t { return mock->evaluate(x, x0); }

        constexpr auto operator==(segment_t const&) const noexcept -> bool = default;
    };

    struct mock_segment_validator_t
    {
        virtual ~mock_segment_validator_t() = default;
        MOCK_METHOD(bool, call, (segment_t const& segment, x_t u_max, x_t x0), (const, noexcept));
    };
    StrictMock<mock_segment_validator_t> mock_segment_validator;

    struct segment_validator_t
    {
        mock_segment_validator_t* mock;
        auto operator()(segment_t const& segment, x_t u_max, x_t x0) const noexcept -> bool
        {
            return mock->call(segment, u_max, x0);
        }
    };

    struct segment_factory_t
    {
        using segment_t = spline_interval_factory_test_t::segment_t;
        using error_t = spline_construction_error_t<x_t>;
        using result_t = std::expected<segment_t, error_t>;

        unpacked_segment_t unpacked_segment{};
        y_t anchor{};
        mock_segment_t* mock = nullptr;
        std::optional<error_t> error;

        auto operator()(cubic_t const& cubic, scalar_t left_endpoint_derivative, x_t width, x_t x0) const noexcept
            -> result_t
        {
            if (error) return std::unexpected{*error};
            return segment_t{
                .unpacked = unpacked_segment,
                .cubic = cubic,
                .left_endpoint_derivative = left_endpoint_derivative,
                .width = width,
                .x0 = x0,
                .anchor = anchor,
                .mock = mock,
            };
        }
    };

    struct mock_right_gain_slope_calculator_t
    {
        virtual ~mock_right_gain_slope_calculator_t() = default;
        MOCK_METHOD(scalar_t, call, (unpacked_segment_t unpacked_segment, x_t width, x_t x0), (const, noexcept));
    };
    StrictMock<mock_right_gain_slope_calculator_t> mock_right_gain_slope_calculator;

    struct right_gain_slope_calculator_t
    {
        mock_right_gain_slope_calculator_t* mock = nullptr;
        auto operator()(unpacked_segment_t unpacked_segment, x_t width, x_t x0) const noexcept -> scalar_t
        {
            return mock->call(unpacked_segment, width, x0);
        }
    };

    using final_endpoint_result_t = std::expected<scalar_t, final_endpoint_rejection_t>;

    struct mock_final_endpoint_acceptance_t
    {
        virtual ~mock_final_endpoint_acceptance_t() = default;
        MOCK_METHOD(final_endpoint_result_t, call,
            (y_t anchor, scalar_t right_gain_slope, final_endpoint_target_t<scalar_t> target, y_t y_limit),
            (const, noexcept));
    };
    StrictMock<mock_final_endpoint_acceptance_t> mock_final_endpoint_acceptance;

    struct final_endpoint_acceptance_t
    {
        mock_final_endpoint_acceptance_t* mock = nullptr;
        auto operator()(y_t anchor, scalar_t right_gain_slope, final_endpoint_target_t<scalar_t> target,
            y_t y_limit) const noexcept -> final_endpoint_result_t
        {
            return mock->call(anchor, right_gain_slope, target, y_limit);
        }
    };

    struct approximant_t
    {
        using x_t = spline_interval_factory_test_t::x_t;

        segment_t segment;
        x_t x0;

        constexpr auto operator==(approximant_t const&) const noexcept -> bool = default;
    };

    struct approximant_factory_t
    {
        using approximant_t = approximant_t;

        constexpr auto operator()(segment_t const& segment, x_t x0) const noexcept -> approximant_t
        {
            return {segment, x0};
        }
    };

    struct mock_hermite_converter_t
    {
        virtual ~mock_hermite_converter_t() = default;
        MOCK_METHOD(cubic_t, call, (jet_t left, jet_t right), (const, noexcept));
    };
    StrictMock<mock_hermite_converter_t> mock_hermite_converter;

    struct hermite_converter_t
    {
        mock_hermite_converter_t* mock = nullptr;
        auto operator()(jet_t left_y, jet_t right_y) const noexcept -> cubic_t { return mock->call(left_y, right_y); }
    };

    struct mock_local_coordinate_converter_t
    {
        virtual ~mock_local_coordinate_converter_t() = default;
        MOCK_METHOD(cubic_t, call, (cubic_t const& normalized, scalar_t width), (const, noexcept));
    };
    StrictMock<mock_local_coordinate_converter_t> mock_local_coordinate_converter;

    struct local_coordinate_converter_t
    {
        mock_local_coordinate_converter_t* mock = nullptr;
        auto operator()(cubic_t const& normalized, scalar_t width) const noexcept -> cubic_t
        {
            return mock->call(normalized, width);
        }
    };

    struct residual_t
    {
        int_t id = 0;
        scalar_t metric_error = 0;
        scalar_t weighted_error = 0;
        scalar_t scale = 0;
        auto operator==(residual_t const&) const noexcept -> bool = default;
    };

    struct sample_target_function_t
    {
        int_t id = 0;
        constexpr auto operator==(sample_target_function_t const&) const noexcept -> bool = default;
    };

    struct mock_residual_estimator_t
    {
        virtual ~mock_residual_estimator_t() = default;
        MOCK_METHOD(residual_t, call,
            (sample_target_function_t sample_target_function, approximant_t approximant, x_t left_x, x_t midpoint_x,
                x_t right_x),
            (const));
    };
    StrictMock<mock_residual_estimator_t> mock_residual_estimator;

    struct residual_estimator_t
    {
        mock_residual_estimator_t* mock = nullptr;
        auto operator()(sample_target_function_t sample_target_function, approximant_t approximant, x_t left_x,
            x_t midpoint_x, x_t right_x) const -> residual_t
        {
            return mock->call(sample_target_function, approximant, left_x, midpoint_x, right_x);
        }
    };

    struct interval_t
    {
        using scalar_t = float_t;
        using segment_t = spline_interval_factory_test_t::segment_t;
        using subdomain_t = spline_interval_factory_test_t::subdomain_t;

        using approximation_t = interval_approximation_t<segment_t, scalar_t, residual_t>;
        subdomain_t subdomain;
        std::optional<approximation_t> approximation;

        constexpr auto operator==(interval_t const&) const noexcept -> bool = default;
    };

    using approximation_t = interval_t::approximation_t;

    static constexpr auto domain_end = x_t{4};
    static constexpr auto y_limit = y_t{1000};

    using sut_t = spline::interval_factory_t<interval_t, segment_factory_t, right_gain_slope_calculator_t,
        segment_validator_t, final_endpoint_acceptance_t, approximant_factory_t, hermite_converter_t,
        local_coordinate_converter_t, residual_estimator_t, domain_end, y_limit>;
    sut_t sut{
        .segment_factory = {
            .unpacked_segment = {91},
            .anchor = y_t{5},
            .mock = &mock_segment,
            .error = std::nullopt,
        },
        .calc_right_gain_slope = right_gain_slope_calculator_t{&mock_right_gain_slope_calculator},
        .validate_segment = segment_validator_t{&mock_segment_validator},
        .accept_final_endpoint = final_endpoint_acceptance_t{&mock_final_endpoint_acceptance},
        .approximant_factory = {},
        .convert_hermite = hermite_converter_t{&mock_hermite_converter},
        .convert_local_coordinate = local_coordinate_converter_t{&mock_local_coordinate_converter},
        .estimate_residual = residual_estimator_t{&mock_residual_estimator},
    };

    sample_target_function_t const sample_target_function{1};
    x_t const left_x = x_t::literal(8); // 2.0
    x_t const midpoint_x = x_t::literal(10); // 2.5
    x_t const right_x = x_t::literal(13); // 3.25, odd raw width = 5
    function_sample_t const left{.x = 2.0, .y = {3.0, 4.0}};
    function_sample_t const midpoint{.x = 2.5, .y = {6.0, 7.0}};
    function_sample_t const right{.x = 3.25, .y = {9.0, 10.0}};
    subdomain_t const subdomain{
        .left_x = left_x,
        .midpoint_x = midpoint_x,
        .right_x = right_x,
        .left = left,
        .midpoint = midpoint,
        .right = right,
    };

    scalar_t const width = 1.25;
    x_t const width_fixed = x_t::literal(5);
    cubic_t const normalized_cubic{1.0, 2.0, 3.0, 4.0};
    cubic_t const local_cubic{10.0, 20.0, 30.0, 40.0};
    unpacked_segment_t const unpacked_segment{91};
    segment_t const segment{
        .unpacked = unpacked_segment,
        .cubic = local_cubic,
        .left_endpoint_derivative = left.y.df,
        .width = width_fixed,
        .x0 = left_x,
        .anchor = y_t{5},
        .mock = &mock_segment,
    };
    scalar_t const right_gain_slope = -2.75;
    residual_t const residual{.id = 14, .weighted_error = 17.0};

    auto make_final_subdomain() const -> subdomain_t
    {
        return {
            .left_x = left_x,
            .midpoint_x = x_t{3},
            .right_x = domain_end,
            .left = left,
            .midpoint = function_sample_t{.x = 3.0, .y = {6.0, 7.0}},
            .right = function_sample_t{.x = 4.0, .y = {9.0, 10.0}},
        };
    }

    // make_final_subdomain()'s right sample, as gain and transfer derivative
    final_endpoint_target_t<scalar_t> const final_target{.gain = 2.25, .transfer_derivative = 10.0};

    auto make_segment(x_t passed_width) -> segment_t
    {
        return {
            .unpacked = unpacked_segment,
            .cubic = local_cubic,
            .left_endpoint_derivative = left.y.df,
            .width = passed_width,
            .x0 = left_x,
            .anchor = sut.segment_factory.anchor,
            .mock = &mock_segment,
        };
    }
};

TEST_F(spline_interval_factory_test_t, runtime_safe_interior_negative_slope_measures_the_same_fixed_segment_it_stores)
{
    auto local_left_y = left.y;
    auto local_right_y = right.y;
    local_left_y.df *= width;
    local_right_y.df *= width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(segment, width_fixed, left_x)).WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, width_fixed, left_x))
        .WillOnce(Return(right_gain_slope));
    EXPECT_CALL(mock_residual_estimator,
        call(sample_target_function, approximant_t{.segment = segment, .x0 = left_x}, left_x, midpoint_x, right_x))
        .WillOnce(Return(residual));

    auto const actual = sut(sample_target_function, subdomain);

    auto const expected = interval_t{
        .subdomain = subdomain,
        .approximation
        = approximation_t{.segment = segment, .right_gain_slope = right_gain_slope, .residual = residual},
    };
    ASSERT_TRUE(actual);
    EXPECT_EQ(expected, *actual);
}

TEST_F(spline_interval_factory_test_t, residual_exception_propagates_after_acceptance)
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{101};

    auto local_left_y = left.y;
    auto local_right_y = right.y;
    local_left_y.df *= width;
    local_right_y.df *= width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(segment, width_fixed, left_x)).WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, width_fixed, left_x))
        .WillOnce(Return(right_gain_slope));
    EXPECT_CALL(mock_residual_estimator,
        call(sample_target_function, approximant_t{.segment = segment, .x0 = left_x}, left_x, midpoint_x, right_x))
        .WillOnce(Throw(failure));

    EXPECT_THAT([&] { static_cast<void>(sut(sample_target_function, subdomain)); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct published_residual_case_t
{
    char const* name;
    scalar_t spline_interval_factory_test_t::residual_t::* field;
    residual_error_reason_t reason;
    scalar_t value;
};

// The estimator is substituted, so it can break the residual contract that the production estimator keeps. Nothing
// that holds the invalid value is returned.
struct spline_interval_factory_residual_admission_test_t : spline_interval_factory_test_t,
                                                           WithParamInterface<published_residual_case_t>
{
    using error_t = residual_error_t<scalar_t, x_t>;

    auto expect_measurement(residual_t const& measured) -> void
    {
        auto local_left_y = left.y;
        auto local_right_y = right.y;
        local_left_y.df *= width;
        local_right_y.df *= width;

        InSequence sequence;
        EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
        EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));
        EXPECT_CALL(mock_segment_validator, call(segment, width_fixed, left_x)).WillOnce(Return(true));
        EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, width_fixed, left_x))
            .WillOnce(Return(right_gain_slope));
        EXPECT_CALL(mock_residual_estimator,
            call(sample_target_function, approximant_t{.segment = segment, .x0 = left_x}, left_x, midpoint_x, right_x))
            .WillOnce(Return(measured));
    }

    // NaN payloads do not compare equal, so nonfinite values are matched by classification
    static auto matches(residual_error_reason_t reason, scalar_t value, x_t left, x_t right) -> Matcher<error_t const&>
    {
        auto const value_matcher = std::isnan(value)
            ? Matcher<scalar_t>{Truly([](scalar_t v) { return std::isnan(v); })}
            : Matcher<scalar_t>{Eq(value)};
        return AllOf(Field(&error_t::reason, reason), Field(&error_t::left, left), Field(&error_t::right, right),
            Field(&error_t::sample, std::nullopt), Field(&error_t::value, value_matcher));
    }
};

TEST_P(spline_interval_factory_residual_admission_test_t, rejects_before_publication)
{
    auto const& param = GetParam();
    auto measured = residual_t{.id = 14, .metric_error = 1.0, .weighted_error = 2.0, .scale = 3.0};
    measured.*param.field = param.value;
    expect_measurement(measured);

    EXPECT_THAT([&] { static_cast<void>(sut(sample_target_function, subdomain)); },
        throws_diagnostic<error_t>(matches(param.reason, param.value, left_x, right_x)));
}

constexpr auto nan = std::numeric_limits<scalar_t>::quiet_NaN();
constexpr auto infinity = std::numeric_limits<scalar_t>::infinity();
using fixture_residual_t = spline_interval_factory_test_t::residual_t;
using enum residual_error_reason_t;

published_residual_case_t const published_residual_cases[] = {
    {"metric_error_nan", &fixture_residual_t::metric_error, published_metric_error_invalid, nan},
    {"metric_error_negative_infinity", &fixture_residual_t::metric_error, published_metric_error_invalid, -infinity},
    {"metric_error_negative", &fixture_residual_t::metric_error, published_metric_error_invalid, -0.5},
    {"metric_error_positive_infinity", &fixture_residual_t::metric_error, published_metric_error_invalid, infinity},
    {"weighted_error_nan", &fixture_residual_t::weighted_error, published_weighted_error_invalid, nan},
    {"weighted_error_negative_infinity", &fixture_residual_t::weighted_error, published_weighted_error_invalid,
        -infinity},
    {"weighted_error_negative", &fixture_residual_t::weighted_error, published_weighted_error_invalid, -0.5},
    {"weighted_error_positive_infinity", &fixture_residual_t::weighted_error, published_weighted_error_invalid,
        infinity},
    {"scale_nan", &fixture_residual_t::scale, published_scale_invalid, nan},
    {"scale_negative_infinity", &fixture_residual_t::scale, published_scale_invalid, -infinity},
    {"scale_negative", &fixture_residual_t::scale, published_scale_invalid, -0.5},
    {"scale_positive_infinity", &fixture_residual_t::scale, published_scale_invalid, infinity},
};
INSTANTIATE_TEST_SUITE_P(fields, spline_interval_factory_residual_admission_test_t, ValuesIn(published_residual_cases),
    test_name_generator_t<published_residual_case_t>{});

TEST_F(spline_interval_factory_residual_admission_test_t, metric_error_takes_precedence)
{
    expect_measurement(residual_t{.id = 14, .metric_error = -1.0, .weighted_error = -2.0, .scale = -3.0});
    EXPECT_THAT([&] { static_cast<void>(sut(sample_target_function, subdomain)); },
        throws_diagnostic<error_t>(matches(published_metric_error_invalid, -1.0, left_x, right_x)));
}

TEST_F(spline_interval_factory_residual_admission_test_t, weighted_error_takes_precedence_over_scale)
{
    expect_measurement(residual_t{.id = 14, .metric_error = 1.0, .weighted_error = -2.0, .scale = -3.0});
    EXPECT_THAT([&] { static_cast<void>(sut(sample_target_function, subdomain)); },
        throws_diagnostic<error_t>(matches(published_weighted_error_invalid, -2.0, left_x, right_x)));
}

TEST_F(spline_interval_factory_residual_admission_test_t, publishes_zero_fields)
{
    auto const measured = residual_t{.id = 14};
    expect_measurement(measured);
    auto const actual = sut(sample_target_function, subdomain);
    ASSERT_TRUE(actual && actual->approximation);
    EXPECT_EQ(actual->approximation->residual, measured);
}

TEST_F(spline_interval_factory_residual_admission_test_t, publishes_largest_finite_fields)
{
    auto const max = std::numeric_limits<scalar_t>::max();
    auto const measured = residual_t{.id = 14, .metric_error = max, .weighted_error = max, .scale = max};
    expect_measurement(measured);
    auto const actual = sut(sample_target_function, subdomain);
    ASSERT_TRUE(actual && actual->approximation);
    EXPECT_EQ(actual->approximation->residual, measured);
}

TEST_F(spline_interval_factory_test_t, runtime_unsafe_final_segment_skips_endpoint_acceptance_and_residual)
{
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const final_width = from_fixed<scalar_t>(final_width_fixed);

    auto local_left_y = final_subdomain.left.y;
    auto local_right_y = final_subdomain.right.y;
    local_left_y.df *= final_width;
    local_right_y.df *= final_width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, final_width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(false));

    auto const actual = sut(sample_target_function, final_subdomain);

    ASSERT_TRUE(actual);
    EXPECT_EQ(*actual,
        (interval_t{
            .subdomain = final_subdomain,
            .approximation = std::nullopt,
        }));
}

TEST_F(spline_interval_factory_test_t, accepted_final_endpoint_publishes_accepted_slope_with_encoded_segment)
{
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const final_width = from_fixed<scalar_t>(final_width_fixed);
    auto const final_segment = make_segment(final_width_fixed);
    auto const encoded_slope = scalar_t{-1.5};
    auto const accepted_slope = scalar_t{0.25};

    auto local_left_y = final_subdomain.left.y;
    auto local_right_y = final_subdomain.right.y;
    local_left_y.df *= final_width;
    local_right_y.df *= final_width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, final_width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, final_width_fixed, left_x))
        .WillOnce(Return(encoded_slope));
    EXPECT_CALL(mock_segment, evaluate(final_subdomain.right_x, final_subdomain.left_x))
        .WillOnce(Return(final_segment.anchor));
    EXPECT_CALL(mock_final_endpoint_acceptance, call(final_segment.anchor, encoded_slope, final_target, y_limit))
        .WillOnce(Return(accepted_slope));
    EXPECT_CALL(mock_residual_estimator,
        call(sample_target_function, approximant_t{.segment = final_segment, .x0 = left_x}, final_subdomain.left_x,
            final_subdomain.midpoint_x, final_subdomain.right_x))
        .WillOnce(Return(residual));

    auto const actual = sut(sample_target_function, final_subdomain);

    ASSERT_TRUE(actual);
    EXPECT_EQ(actual->approximation,
        (approximation_t{.segment = final_segment, .right_gain_slope = accepted_slope, .residual = residual}));
}

TEST_F(spline_interval_factory_test_t, packed_endpoint_anchor_controls_final_requiredness)
{
    sut.segment_factory.anchor = y_t{-1};
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const final_width = from_fixed<scalar_t>(final_width_fixed);
    auto const represented_slope = scalar_t{1.5};

    auto local_left_y = final_subdomain.left.y;
    auto local_right_y = final_subdomain.right.y;
    local_left_y.df *= final_width;
    local_right_y.df *= final_width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, final_width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, final_width_fixed, left_x))
        .WillOnce(Return(represented_slope));
    EXPECT_CALL(mock_segment, evaluate(final_subdomain.right_x, final_subdomain.left_x)).WillOnce(Return(y_t{-1}));
    EXPECT_CALL(mock_final_endpoint_acceptance, call(y_t{-1}, represented_slope, final_target, y_limit))
        .WillOnce(Return(std::unexpected{final_endpoint_rejection_t::encoding_not_usable}));

    auto const actual = sut(sample_target_function, final_subdomain);

    ASSERT_TRUE(actual);
    EXPECT_FALSE(actual->approximation.has_value());
    EXPECT_EQ(final_subdomain.right.y.f, scalar_t{9});
}

TEST_F(spline_interval_factory_test_t, rejected_right_gain_slope_controls_final_requiredness)
{
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const final_width = from_fixed<scalar_t>(final_width_fixed);
    auto const represented_slope = scalar_t{-1.5};

    auto local_left_y = final_subdomain.left.y;
    auto local_right_y = final_subdomain.right.y;
    local_left_y.df *= final_width;
    local_right_y.df *= final_width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, final_width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, final_width_fixed, left_x))
        .WillOnce(Return(represented_slope));
    EXPECT_CALL(mock_segment, evaluate(final_subdomain.right_x, final_subdomain.left_x)).WillOnce(Return(y_t{5}));
    EXPECT_CALL(mock_final_endpoint_acceptance, call(y_t{5}, represented_slope, final_target, y_limit))
        .WillOnce(Return(std::unexpected{final_endpoint_rejection_t::encoding_not_usable}));

    auto const actual = sut(sample_target_function, final_subdomain);

    auto const target_gain = final_subdomain.right.y.f / final_subdomain.right.x;
    auto const target_gain_slope = (final_subdomain.right.y.df - target_gain) / final_subdomain.right.x;
    ASSERT_GT(target_gain_slope, scalar_t{0});
    ASSERT_TRUE(actual);
    EXPECT_FALSE(actual->approximation.has_value());
}

TEST_F(spline_interval_factory_test_t, falling_final_target_is_a_construction_error)
{
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const represented_slope = scalar_t{-1.5};

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(_, _)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, _)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, final_width_fixed, left_x))
        .WillOnce(Return(represented_slope));
    EXPECT_CALL(mock_segment, evaluate(final_subdomain.right_x, final_subdomain.left_x)).WillOnce(Return(y_t{5}));
    EXPECT_CALL(mock_final_endpoint_acceptance, call(y_t{5}, represented_slope, final_target, y_limit))
        .WillOnce(Return(std::unexpected{final_endpoint_rejection_t::target_gain_falls}));

    auto const actual = sut(sample_target_function, final_subdomain);

    ASSERT_FALSE(actual);
    EXPECT_EQ(actual.error(),
        (segment_factory_t::error_t{
            .reason = spline_construction_error_reason_t::final_gain_decreasing,
            .left = left_x,
            .right = domain_end,
        }));
}

TEST_F(spline_interval_factory_test_t, endpoint_required_final_interval_outranks_large_optional_interior_residual)
{
    sut.segment_factory.anchor = y_t{-1};
    auto const final_subdomain = make_final_subdomain();
    auto const final_width_fixed = final_subdomain.width();
    auto const final_width = from_fixed<scalar_t>(final_width_fixed);
    auto const represented_slope = scalar_t{1.5};

    auto local_left_y = final_subdomain.left.y;
    auto local_right_y = final_subdomain.right.y;
    local_left_y.df *= final_width;
    local_right_y.df *= final_width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, final_width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_validator, call(make_segment(final_width_fixed), final_width_fixed, left_x))
        .WillOnce(Return(true));
    EXPECT_CALL(mock_right_gain_slope_calculator, call(unpacked_segment, final_width_fixed, left_x))
        .WillOnce(Return(represented_slope));
    EXPECT_CALL(mock_segment, evaluate(final_subdomain.right_x, final_subdomain.left_x)).WillOnce(Return(y_t{-1}));
    EXPECT_CALL(mock_final_endpoint_acceptance, call(y_t{-1}, represented_slope, final_target, y_limit))
        .WillOnce(Return(std::unexpected{final_endpoint_rejection_t::encoding_not_usable}));

    auto const mandatory_final = sut(sample_target_function, final_subdomain);
    ASSERT_TRUE(mandatory_final);
    ASSERT_FALSE(mandatory_final->approximation.has_value());

    auto const optional_interior = interval_t{
        .subdomain = subdomain,
        .approximation = approximation_t{.segment = segment,
            .right_gain_slope = right_gain_slope,
            .residual = residual_t{.id = 99, .weighted_error = 1e9}},
    };
    auto pool = std::priority_queue<interval_t, std::vector<interval_t>, interval_priority_less_t>{};
    pool.push(optional_interior);
    pool.push(*mandatory_final);

    EXPECT_FALSE(pool.top().approximation.has_value());
    EXPECT_EQ(pool.top().subdomain.right_x, domain_end);
}

TEST_F(spline_interval_factory_test_t, exhausted_segment_search_returns_geometry_without_approximation)
{
    sut.segment_factory.error = segment_factory_t::error_t{
        .reason = spline_construction_error_reason_t::segment_not_representable,
        .left = left_x,
        .right = right_x,
    };
    auto local_left_y = left.y;
    auto local_right_y = right.y;
    local_left_y.df *= width;
    local_right_y.df *= width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));

    auto const actual = sut(sample_target_function, subdomain);

    ASSERT_TRUE(actual);
    EXPECT_EQ(*actual, (interval_t{.subdomain = subdomain, .approximation = std::nullopt}));
}

TEST_F(spline_interval_factory_test_t, segment_construction_error_skips_runtime_safety_and_residual)
{
    auto const failure = segment_factory_t::error_t{
        .reason = spline_construction_error_reason_t::gain_anchor_not_representable,
        .left = left_x,
        .right = right_x,
    };
    sut.segment_factory.error = failure;

    auto local_left_y = left.y;
    auto local_right_y = right.y;
    local_left_y.df *= width;
    local_right_y.df *= width;

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));

    auto const actual = sut(sample_target_function, subdomain);

    ASSERT_FALSE(actual);
    EXPECT_EQ(actual.error(), failure);
}

// Covers the checks between polynomial stages. Segment construction is mocked here as well, so a strict mock rejects
// any call past the stage that failed.
struct spline_interval_factory_polynomial_test_t : spline_interval_factory_test_t
{
    using limits_t = std::numeric_limits<scalar_t>;
    using reason_t = segment_polynomial_error_reason_t;
    using polynomial_error_t = segment_polynomial_error_t<scalar_t, x_t>;
    using segment_result_t = segment_factory_t::result_t;

    struct mock_segment_factory_t
    {
        virtual ~mock_segment_factory_t() = default;
        MOCK_METHOD(segment_result_t, call,
            (cubic_t const& cubic, scalar_t left_endpoint_derivative, x_t width, x_t x0), (const, noexcept));
    };
    StrictMock<mock_segment_factory_t> mock_segment_factory;

    struct mocked_segment_factory_t
    {
        using error_t = segment_factory_t::error_t;

        mock_segment_factory_t* mock = nullptr;
        auto operator()(cubic_t const& cubic, scalar_t left_endpoint_derivative, x_t width, x_t x0) const noexcept
            -> segment_result_t
        {
            return mock->call(cubic, left_endpoint_derivative, width, x0);
        }
    };

    using polynomial_sut_t = spline::interval_factory_t<interval_t, mocked_segment_factory_t,
        right_gain_slope_calculator_t, segment_validator_t, final_endpoint_acceptance_t, approximant_factory_t,
        hermite_converter_t, local_coordinate_converter_t, residual_estimator_t, domain_end, y_limit>;
    polynomial_sut_t const polynomial_sut{
        .segment_factory = {&mock_segment_factory},
        .calc_right_gain_slope = sut.calc_right_gain_slope,
        .validate_segment = sut.validate_segment,
        .accept_final_endpoint = sut.accept_final_endpoint,
        .approximant_factory = {},
        .convert_hermite = sut.convert_hermite,
        .convert_local_coordinate = sut.convert_local_coordinate,
        .estimate_residual = sut.estimate_residual,
    };

    auto make_subdomain(scalar_t left_tangent, scalar_t right_tangent) const -> subdomain_t
    {
        auto result = subdomain;
        result.left.y.df = left_tangent;
        result.right.y.df = right_tangent;
        return result;
    }

    auto expect_rejected(subdomain_t const& rejected, reason_t reason, std::optional<int_t> degree) const -> void
    {
        EXPECT_THAT([&] { static_cast<void>(polynomial_sut(sample_target_function, rejected)); },
            throws_diagnostic<polynomial_error_t>(
                polynomial_error_t{.reason = reason, .degree = degree, .left = left_x, .right = right_x}));
    }
};

struct tangent_overflow_case_t
{
    char const* name;
    scalar_t left;
    scalar_t right;
    segment_polynomial_error_reason_t reason;
};

struct spline_interval_factory_tangent_overflow_test_t : spline_interval_factory_polynomial_test_t,
                                                         WithParamInterface<tangent_overflow_case_t>
{};

// every sampled tangent is finite, but the interval is wider than 1
TEST_P(spline_interval_factory_tangent_overflow_test_t, throws_before_hermite_conversion)
{
    expect_rejected(make_subdomain(GetParam().left, GetParam().right), GetParam().reason, std::nullopt);
}

tangent_overflow_case_t const tangent_overflow_cases[] = {
    {"left_positive", std::numeric_limits<scalar_t>::max(), 10.0,
        segment_polynomial_error_reason_t::left_tangent_not_finite},
    {"left_negative", std::numeric_limits<scalar_t>::lowest(), 10.0,
        segment_polynomial_error_reason_t::left_tangent_not_finite},
    {"right_positive", 4.0, std::numeric_limits<scalar_t>::max(),
        segment_polynomial_error_reason_t::right_tangent_not_finite},
    {"right_negative", 4.0, std::numeric_limits<scalar_t>::lowest(),
        segment_polynomial_error_reason_t::right_tangent_not_finite},
    {"both", std::numeric_limits<scalar_t>::max(), std::numeric_limits<scalar_t>::max(),
        segment_polynomial_error_reason_t::left_tangent_not_finite},
};
INSTANTIATE_TEST_SUITE_P(products, spline_interval_factory_tangent_overflow_test_t, ValuesIn(tangent_overflow_cases),
    test_name_generator_t<tangent_overflow_case_t>{});

struct finite_tangent_case_t
{
    char const* name;
    scalar_t left;
    scalar_t right;
};

struct spline_interval_factory_finite_tangent_test_t : spline_interval_factory_polynomial_test_t,
                                                       WithParamInterface<finite_tangent_case_t>
{};

// the segment factory still receives the sampled left derivative, not one recovered from the cubic
TEST_P(spline_interval_factory_finite_tangent_test_t, reaches_segment_construction)
{
    auto const finite_subdomain = make_subdomain(GetParam().left, GetParam().right);
    auto const local_left_y = jet_t{left.y.f, GetParam().left * width};
    auto const local_right_y = jet_t{right.y.f, GetParam().right * width};

    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(local_left_y, local_right_y)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(local_cubic));
    EXPECT_CALL(mock_segment_factory, call(local_cubic, GetParam().left, width_fixed, left_x))
        .WillOnce(Return(segment_result_t{std::unexpected{segment_factory_t::error_t{
            .reason = spline_construction_error_reason_t::segment_not_representable,
            .left = left_x,
            .right = right_x,
        }}}));

    auto const actual = polynomial_sut(sample_target_function, finite_subdomain);

    ASSERT_TRUE(actual);
    EXPECT_EQ(*actual, (interval_t{.subdomain = finite_subdomain, .approximation = std::nullopt}));
}

finite_tangent_case_t const finite_tangent_cases[] = {
    {"negative_left", -4.0, 10.0},
    {"negative_right", 4.0, -10.0},
    {"zero", 0.0, 0.0},
    {"large", std::numeric_limits<scalar_t>::max() / 2, std::numeric_limits<scalar_t>::lowest() / 2},
};
INSTANTIATE_TEST_SUITE_P(tangents, spline_interval_factory_finite_tangent_test_t, ValuesIn(finite_tangent_cases),
    test_name_generator_t<finite_tangent_case_t>{});

struct nonfinite_coefficient_case_t
{
    char const* name;
    std::size_t index;
    int_t degree;
    scalar_t value;
};

// The local linear coefficient is never encoded, and neither is the constant of a segment that starts at the origin.
// Both are checked anyway.
struct spline_interval_factory_nonfinite_coefficient_test_t : spline_interval_factory_polynomial_test_t,
                                                              WithParamInterface<nonfinite_coefficient_case_t>
{
    static auto corrupt(cubic_t cubic) -> cubic_t
    {
        cubic[GetParam().index] = GetParam().value;
        return cubic;
    }
};

TEST_P(spline_interval_factory_nonfinite_coefficient_test_t, normalized_failure_throws_before_local_conversion)
{
    EXPECT_CALL(mock_hermite_converter, call(_, _)).WillOnce(Return(corrupt(normalized_cubic)));

    expect_rejected(subdomain, reason_t::normalized_coefficient_not_finite, GetParam().degree);
}

TEST_P(spline_interval_factory_nonfinite_coefficient_test_t, local_failure_throws_before_segment_construction)
{
    InSequence sequence;
    EXPECT_CALL(mock_hermite_converter, call(_, _)).WillOnce(Return(normalized_cubic));
    EXPECT_CALL(mock_local_coordinate_converter, call(normalized_cubic, width)).WillOnce(Return(corrupt(local_cubic)));

    expect_rejected(subdomain, reason_t::local_coefficient_not_finite, GetParam().degree);
}

auto nonfinite_coefficient_cases() -> std::vector<nonfinite_coefficient_case_t>
{
    constexpr auto nan = std::numeric_limits<scalar_t>::quiet_NaN();
    constexpr auto inf = std::numeric_limits<scalar_t>::infinity();
    return {
        {"cubic_nan", 0, 3, nan},
        {"cubic_positive_infinity", 0, 3, inf},
        {"cubic_negative_infinity", 0, 3, -inf},
        {"quadratic_nan", 1, 2, nan},
        {"quadratic_positive_infinity", 1, 2, inf},
        {"quadratic_negative_infinity", 1, 2, -inf},
        {"linear_nan", 2, 1, nan},
        {"linear_positive_infinity", 2, 1, inf},
        {"linear_negative_infinity", 2, 1, -inf},
        {"constant_nan", 3, 0, nan},
        {"constant_positive_infinity", 3, 0, inf},
        {"constant_negative_infinity", 3, 0, -inf},
    };
}
INSTANTIATE_TEST_SUITE_P(coefficients, spline_interval_factory_nonfinite_coefficient_test_t,
    ValuesIn(nonfinite_coefficient_cases()), test_name_generator_t<nonfinite_coefficient_case_t>{});

} // namespace interval_factory_tests

} // namespace
} // namespace crv::spline
