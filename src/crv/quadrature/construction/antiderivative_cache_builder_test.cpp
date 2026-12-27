// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "antiderivative_cache_builder.hpp"
#include <crv/math/compensated_accumulator.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <vector>

namespace crv::quadrature::construction {
namespace {

struct quadrature_antiderivative_cache_builder_test_t : Test
{
    using scalar_t = float_t;
    using sut_t = antiderivative_cache_builder_t<scalar_t, scalar_t>;
    using result_t = sut_t::result_t;
    using cache_t = sut_t::cache_t;

    sut_t sut{};
};

TEST_F(quadrature_antiderivative_cache_builder_test_t, append_none)
{
    auto const actual = std::move(sut).finalize();
    auto const expected = result_t{
        .cache = cache_t{{0.0}, {0.0}},
        .achieved_error = 0.0,
        .max_error = 0.0,
        .refinement_limited = false,
    };

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_antiderivative_cache_builder_test_t, append_one)
{
    sut.append(1.3, 5.7, 7.11);
    auto const actual = std::move(sut).finalize();
    auto const expected = result_t{
        .cache = cache_t{{0.0, 1.3}, {0.0, 5.7}},
        .achieved_error = 7.11,
        .max_error = 7.11,
        .refinement_limited = false,
    };

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_antiderivative_cache_builder_test_t, append_many)
{
    sut.append(1.3, 5.7, 7.11);
    sut.append(13.17, 17.19, 53.59);
    sut.append(23.29, 31.37, 41.43);

    auto const actual = std::move(sut).finalize();
    auto const expected = result_t{
        .cache = cache_t{{0.0, 1.3, 13.17, 23.29}, {0.0, 5.7, 5.7 + 17.19, 5.7 + 17.19 + 31.37}},
        .achieved_error = 7.11 + 53.59 + 41.43,
        .max_error = 53.59,
        .refinement_limited = false,
    };

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_antiderivative_cache_builder_test_t, retains_refinement_limit_diagnostic)
{
    sut.append(1.0, 2.0, 3.0, true);
    sut.append(2.0, 4.0, 5.0, false);

    EXPECT_TRUE(std::move(sut).finalize().refinement_limited);
}

TEST_F(quadrature_antiderivative_cache_builder_test_t, settled_segments_have_no_limited_mean_error)
{
    sut.append(1.0, 2.0, 3.0);

    EXPECT_EQ(std::move(sut).finalize().limited_mean_error, std::nullopt);
}

TEST_F(quadrature_antiderivative_cache_builder_test_t, retains_signed_and_zero_areas)
{
    sut.append(1.0, -2.0, 0.0);
    sut.append(2.0, 0.0, 0.0);
    sut.append(3.0, 5.0, 0.0);

    EXPECT_EQ(std::move(sut).finalize().cache, (cache_t{{0.0, 1.0, 2.0, 3.0}, {0.0, -2.0, -2.0, 3.0}}));
}

// --------------------------------------------------------------------------------------------------------------------
// limited mean error
//
// A mean over [0, x] divides the errors of every limited segment before x by x.
// --------------------------------------------------------------------------------------------------------------------

struct limited_segment_t
{
    float_t right_bound;
    float_t error;
    bool limited;
};

struct limited_mean_error_case_t
{
    char const* name;
    float_t first_query;
    std::vector<limited_segment_t> segments;
    mean_error_t<float_t> expected;
};

struct quadrature_antiderivative_cache_builder_limited_mean_error_test_t
    : quadrature_antiderivative_cache_builder_test_t,
      WithParamInterface<limited_mean_error_case_t>
{};

TEST_P(quadrature_antiderivative_cache_builder_limited_mean_error_test_t, finds_largest_and_its_coordinate)
{
    auto builder = sut_t{GetParam().first_query};
    for (auto const& segment : GetParam().segments)
    {
        builder.append(segment.right_bound, 1.0, segment.error, segment.limited);
    }

    EXPECT_EQ(std::move(builder).finalize().limited_mean_error, GetParam().expected);
}

limited_mean_error_case_t const limited_mean_error_cases[] = {
    {"one", 0.0, {{2.0, 3.0, true}}, {.error = 1.5, .coordinate = 2.0}},
    {"without_measured_error", 0.0, {{2.0, 0.0, true}}, {.error = 0.0, .coordinate = 2.0}},
    {"settled_segments_do_not_contribute", 0.0, {{1.0, 8.0, false}, {2.0, 3.0, true}, {4.0, 8.0, false}},
        {.error = 1.5, .coordinate = 2.0}},
    {"earlier_error_dilutes", 0.0, {{1.0, 3.0, true}, {4.0, 1.0, true}}, {.error = 3.0, .coordinate = 1.0}},
    {"later_error_accumulates", 0.0, {{1.0, 1.0, true}, {4.0, 7.0, true}}, {.error = 2.0, .coordinate = 4.0}},
    // means are never used at 1/4, so its error is first seen at 2
    {"before_first_query", 2.0, {{0.25, 3.0, true}, {8.0, 1.0, false}}, {.error = 1.5, .coordinate = 2.0}},
    {"errors_before_first_query_accumulate", 2.0, {{0.25, 3.0, true}, {0.5, 1.0, true}},
        {.error = 2.0, .coordinate = 2.0}},
};
INSTANTIATE_TEST_SUITE_P(segments, quadrature_antiderivative_cache_builder_limited_mean_error_test_t,
    ValuesIn(limited_mean_error_cases), test_name_generator_t<limited_mean_error_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// segment admission
// --------------------------------------------------------------------------------------------------------------------

struct rejected_segment_case_t
{
    char const* name;
    float_t right_bound;
    float_t area;
    float_t error;
    antiderivative_cache_error_reason_t reason;
};

struct quadrature_antiderivative_cache_builder_rejected_segment_test_t : quadrature_antiderivative_cache_builder_test_t,
                                                                         WithParamInterface<rejected_segment_case_t>
{};

TEST_P(quadrature_antiderivative_cache_builder_rejected_segment_test_t, reports_reason_and_segment)
{
    using error_t = antiderivative_cache_error_t<scalar_t>;
    auto const& param = GetParam();
    sut.append(1.5, 2.0, 0.25);

    EXPECT_THAT([&] { sut.append(param.right_bound, param.area, param.error); },
        throws_diagnostic<error_t>(AllOf(Field(&error_t::reason, param.reason), Field(&error_t::left, 1.5),
            Field(&error_t::right, NanSensitiveDoubleEq(param.right_bound)))));
}

using limits_t = std::numeric_limits<float_t>;
using reason_t = antiderivative_cache_error_reason_t;
rejected_segment_case_t const rejected_segment_cases[] = {
    {"nan_boundary", limits_t::quiet_NaN(), 1.0, 0.0, reason_t::boundary_not_finite},
    // infinity is above every finite boundary, so ordering alone would accept it
    {"positive_infinite_boundary", limits_t::infinity(), 1.0, 0.0, reason_t::boundary_not_finite},
    {"negative_infinite_boundary", -limits_t::infinity(), 1.0, 0.0, reason_t::boundary_not_finite},
    {"duplicate_boundary", 1.5, 1.0, 0.0, reason_t::boundary_not_increasing},
    {"decreasing_boundary", 1.25, 1.0, 0.0, reason_t::boundary_not_increasing},
    {"nan_area", 2.0, limits_t::quiet_NaN(), 0.0, reason_t::area_not_finite},
    {"positive_infinite_area", 2.0, limits_t::infinity(), 0.0, reason_t::area_not_finite},
    {"negative_infinite_area", 2.0, -limits_t::infinity(), 0.0, reason_t::area_not_finite},
    // max() would discard this one
    {"nan_error", 2.0, 1.0, limits_t::quiet_NaN(), reason_t::error_not_finite},
    {"positive_infinite_error", 2.0, 1.0, limits_t::infinity(), reason_t::error_not_finite},
    {"negative_infinite_error", 2.0, 1.0, -limits_t::infinity(), reason_t::error_not_finite},
    {"negative_error", 2.0, 1.0, -limits_t::denorm_min(), reason_t::error_negative},
    // the total would overflow as well, but the segment is at fault
    {"invalid_error_with_overflowing_total", 2.0, limits_t::max(), limits_t::quiet_NaN(), reason_t::error_not_finite},
};
INSTANTIATE_TEST_SUITE_P(segments, quadrature_antiderivative_cache_builder_rejected_segment_test_t,
    ValuesIn(rejected_segment_cases), test_name_generator_t<rejected_segment_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// running totals
//
// Every segment here is finite. Only adding them up can fail. The compensated accumulator is the one used in
// production.
// --------------------------------------------------------------------------------------------------------------------

template <typename t_accumulator_t> struct quadrature_antiderivative_cache_builder_total_test_t : Test
{
    using scalar_t = float_t;
    using sut_t = antiderivative_cache_builder_t<scalar_t, t_accumulator_t>;
    using result_t = sut_t::result_t;
    using cache_t = sut_t::cache_t;
    using error_t = antiderivative_cache_error_t<scalar_t>;
    using reason_t = antiderivative_cache_error_reason_t;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    sut_t sut{};

    auto expect_rejected(scalar_t area, scalar_t error, reason_t reason) -> void
    {
        EXPECT_THAT([&] { sut.append(2.0, area, error); },
            throws_diagnostic<error_t>(error_t{.reason = reason, .left = 1.0, .right = 2.0}));
    }
};

using accumulators_t = Types<float_t, compensated_accumulator_t<float_t>>;
TYPED_TEST_SUITE(quadrature_antiderivative_cache_builder_total_test_t, accumulators_t);

TYPED_TEST(quadrature_antiderivative_cache_builder_total_test_t, retains_largest_finite_totals)
{
    auto const half = this->max_value / 2;
    this->sut.append(1.0, -half, half);
    this->sut.append(2.0, -half, half);

    EXPECT_EQ(std::move(this->sut).finalize(),
        (typename TestFixture::result_t{
            .cache = typename TestFixture::cache_t{{0.0, 1.0, 2.0}, {0.0, -half, -this->max_value}},
            .achieved_error = this->max_value,
            .max_error = half,
            .refinement_limited = false,
        }));
}

TYPED_TEST(quadrature_antiderivative_cache_builder_total_test_t, rejects_positive_area_overflow)
{
    this->sut.append(1.0, 0.75 * this->max_value, 0.0);
    this->expect_rejected(0.75 * this->max_value, 0.0, TestFixture::reason_t::area_total_not_finite);
}

TYPED_TEST(quadrature_antiderivative_cache_builder_total_test_t, rejects_negative_area_overflow)
{
    this->sut.append(1.0, -0.75 * this->max_value, 0.0);
    this->expect_rejected(-0.75 * this->max_value, 0.0, TestFixture::reason_t::area_total_not_finite);
}

// the areas cancel, so only the errors can fail
TYPED_TEST(quadrature_antiderivative_cache_builder_total_test_t, rejects_error_overflow)
{
    this->sut.append(1.0, 3.0, 0.75 * this->max_value);
    this->expect_rejected(-3.0, 0.75 * this->max_value, TestFixture::reason_t::error_total_not_finite);
}

// a limited segment is still an ordinary result until its totals are not
TYPED_TEST(quadrature_antiderivative_cache_builder_total_test_t, refinement_limit_does_not_excuse_overflow)
{
    this->sut.append(1.0, 3.0, 0.75 * this->max_value, true);
    this->expect_rejected(3.0, 0.75 * this->max_value, TestFixture::reason_t::error_total_not_finite);
}

struct quadrature_antiderivative_cache_builder_compensation_test_t
    : quadrature_antiderivative_cache_builder_total_test_t<compensated_accumulator_t<float_t>>
{
    // total that rounds up by half a unit when the largest scalar is added to it
    static constexpr auto total = scalar_t{-0x1.7600f3d6a0aebp+1022};
};

// The accumulator's own state shows that a finite sum does not prove that the compensation is finite.
TEST_F(quadrature_antiderivative_cache_builder_compensation_test_t, compensation_can_overflow_alone)
{
    auto accumulator = compensated_accumulator_t<scalar_t>{};
    accumulator += total;
    accumulator += max_value;

    EXPECT_TRUE(std::isfinite(accumulator.sum) && !std::isfinite(accumulator.compensation));
}

TEST_F(quadrature_antiderivative_cache_builder_compensation_test_t, rejects_overflowed_compensation)
{
    sut.append(1.0, total, 0.0);
    expect_rejected(max_value, 0.0, reason_t::area_total_not_finite);
}

// --------------------------------------------------------------------------------------------------------------------
// accumulator contract
//
// The builder checks an accumulator's state and the total it publishes separately. These substitutes control the two
// independently, so each check can fail alone, for both running totals. With the production accumulator, only the
// signed areas can overflow the compensation alone. The errors are nonnegative, so that failure of the error total is
// reachable here only by substitution.
// --------------------------------------------------------------------------------------------------------------------

struct quadrature_antiderivative_cache_builder_accumulator_test_t : Test
{
    using scalar_t = float_t;

    // keeps a plain total, but reports its state unusable once the poison value has been added
    struct stub_accumulator_t
    {
        static constexpr auto poison = scalar_t{13.0};

        scalar_t total{};
        bool usable = true;

        constexpr auto operator+=(scalar_t value) -> void
        {
            usable = usable && value != poison;
            total += value;
        }

        constexpr operator scalar_t() const { return total; }

        friend constexpr auto isfinite(stub_accumulator_t const& accumulator) noexcept -> bool
        {
            return accumulator.usable;
        }
    };

    // provides everything but classification, so its state could only be judged by the total it converts to
    struct conversion_only_accumulator_t
    {
        scalar_t total{};

        constexpr auto operator+=(scalar_t value) -> void { total += value; }
        constexpr operator scalar_t() const { return total; }
    };
};

static_assert(detail::cache_accumulator<float_t, float_t>);
static_assert(detail::cache_accumulator<compensated_accumulator_t<float_t>, float_t>);
static_assert(
    detail::cache_accumulator<quadrature_antiderivative_cache_builder_accumulator_test_t::stub_accumulator_t, float_t>);
static_assert(!detail::cache_accumulator<
    quadrature_antiderivative_cache_builder_accumulator_test_t::conversion_only_accumulator_t, float_t>);

struct accumulator_state_case_t
{
    char const* name;
    float_t first_area;
    float_t first_error;
    float_t area;
    float_t error;
    antiderivative_cache_error_reason_t reason;
};

struct quadrature_antiderivative_cache_builder_accumulator_state_test_t
    : quadrature_antiderivative_cache_builder_accumulator_test_t,
      WithParamInterface<accumulator_state_case_t>
{
    using sut_t = antiderivative_cache_builder_t<scalar_t, stub_accumulator_t>;
    using error_t = antiderivative_cache_error_t<scalar_t>;

    sut_t sut{};
};

// The payload names the last retained boundary, which shows that the segment was rejected before it was retained.
TEST_P(quadrature_antiderivative_cache_builder_accumulator_state_test_t, rejects_before_retaining_segment)
{
    auto const& param = GetParam();
    sut.append(1.0, param.first_area, param.first_error);

    EXPECT_THAT([&] { sut.append(2.0, param.area, param.error); },
        throws_diagnostic<error_t>(error_t{.reason = param.reason, .left = 1.0, .right = 2.0}));
}

using stub_accumulator_t = quadrature_antiderivative_cache_builder_accumulator_test_t::stub_accumulator_t;
accumulator_state_case_t const accumulator_state_cases[] = {
    {"unusable_area_state_with_finite_total", 1.0, 0.0, stub_accumulator_t::poison, 0.0,
        reason_t::area_total_not_finite},
    {"unusable_error_state_with_finite_total", 1.0, 0.0, 1.0, stub_accumulator_t::poison,
        reason_t::error_total_not_finite},
    // the state is still usable, but the total it publishes is not
    {"nonfinite_area_total_of_usable_state", 0.75 * limits_t::max(), 0.0, 0.75 * limits_t::max(), 0.0,
        reason_t::area_total_not_finite},
    {"nonfinite_error_total_of_usable_state", 1.0, 0.75 * limits_t::max(), 1.0, 0.75 * limits_t::max(),
        reason_t::error_total_not_finite},
};
INSTANTIATE_TEST_SUITE_P(states, quadrature_antiderivative_cache_builder_accumulator_state_test_t,
    ValuesIn(accumulator_state_cases), test_name_generator_t<accumulator_state_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// constant evaluation
// --------------------------------------------------------------------------------------------------------------------

constexpr auto builds_at_compile_time() -> bool
{
    using sut_t = antiderivative_cache_builder_t<float_t, compensated_accumulator_t<float_t>>;
    auto sut = sut_t{};
    sut.append(1.0, -2.0, 0.5);
    sut.append(3.0, 2.0, 0.25);
    return std::move(sut).finalize()
        == sut_t::result_t{
            .cache = sut_t::cache_t{{0.0, 1.0, 3.0}, {0.0, -2.0, 0.0}},
            .achieved_error = 0.75,
            .max_error = 0.5,
        };
}
static_assert(builds_at_compile_time());

} // namespace
} // namespace crv::quadrature::construction
