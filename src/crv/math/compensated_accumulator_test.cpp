// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "compensated_accumulator.hpp"
#include <crv/math/limits.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>

namespace crv {
namespace {

struct compensated_accumulator_test_t : Test
{
    // use float32_t so it drifts sooner than float64_t
    using scalar_t = float32_t;
    using sut_t = compensated_accumulator_t<scalar_t>;

    static constexpr auto iterations = int_t{1'000'000};
};

TEST_F(compensated_accumulator_test_t, sums_normally)
{
    auto sut = sut_t{};

    for (auto i = 0; i < iterations; ++i) sut += static_cast<scalar_t>(i);

    EXPECT_EQ(static_cast<float>(iterations * (iterations - 1)) / 2, static_cast<float>(sut));
}

TEST_F(compensated_accumulator_test_t, catches_vanishing_udates)
{
    auto const large_value = scalar_t{1.0};
    auto const small_value = std::numeric_limits<scalar_t>::epsilon() / 10;
    auto const expected_change = small_value * iterations;

    auto reference = large_value;
    auto sut = sut_t{large_value};
    for (int i = 0; i < iterations; ++i)
    {
        reference += small_value;
        sut += small_value;
    }

    EXPECT_EQ(reference, large_value);
    EXPECT_EQ(static_cast<float>(sut), large_value + expected_change);
}

TEST_F(compensated_accumulator_test_t, final_conversion_includes_compensation)
{
    auto const sut = sut_t{.sum = scalar_t{1}, .compensation = scalar_t{2}};
    EXPECT_DOUBLE_EQ(sut.sum, 1.0);
    EXPECT_DOUBLE_EQ(static_cast<scalar_t>(sut), 3.0);
}

// --------------------------------------------------------------------------------------------------------------------
// classification
// --------------------------------------------------------------------------------------------------------------------

struct compensated_accumulator_classification_case_t
{
    char const* name;
    compensated_accumulator_t<float_t> sut;
    bool expected;
};

struct compensated_accumulator_classification_test_t : TestWithParam<compensated_accumulator_classification_case_t>
{};

TEST_P(compensated_accumulator_classification_test_t, isfinite)
{
    EXPECT_EQ(GetParam().expected, isfinite(GetParam().sut));
}

using classification_limits_t = std::numeric_limits<float_t>;
compensated_accumulator_classification_case_t const compensated_accumulator_classification_cases[] = {
    {"zero", {}, true},
    {"finite_sum_and_compensation", {.sum = 1.0, .compensation = -0x1p-60}, true},
    {"largest_finite_fields", {.sum = classification_limits_t::max(), .compensation = -classification_limits_t::max()},
        true},
    {"positive_infinite_sum", {.sum = classification_limits_t::infinity()}, false},
    {"negative_infinite_sum", {.sum = -classification_limits_t::infinity()}, false},
    {"nan_sum", {.sum = classification_limits_t::quiet_NaN()}, false},
    // the sum alone does not show these
    {"positive_infinite_compensation", {.sum = 1.0, .compensation = classification_limits_t::infinity()}, false},
    {"negative_infinite_compensation", {.sum = 1.0, .compensation = -classification_limits_t::infinity()}, false},
    {"nan_compensation", {.sum = 1.0, .compensation = classification_limits_t::quiet_NaN()}, false},
};
INSTANTIATE_TEST_SUITE_P(states, compensated_accumulator_classification_test_t,
    ValuesIn(compensated_accumulator_classification_cases),
    test_name_generator_t<compensated_accumulator_classification_case_t>{});

// states reached by adding, rather than constructed directly
struct compensated_accumulator_added_classification_test_t : Test
{
    using scalar_t = float_t;
    using sut_t = compensated_accumulator_t<scalar_t>;

    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    // total that rounds up by half a unit when the largest scalar is added to it
    static constexpr auto total = scalar_t{-0x1.7600f3d6a0aebp+1022};

    sut_t sut{};
};

TEST_F(compensated_accumulator_added_classification_test_t, overflowed_sum_is_not_finite)
{
    sut += max_value;
    sut += max_value;

    EXPECT_FALSE(isfinite(sut));
}

// The exact sum is finite and the sum field holds it, rounded. Computing the error of that rounding overflows.
TEST_F(compensated_accumulator_added_classification_test_t, overflowed_compensation_is_not_finite)
{
    sut += total;
    sut += max_value;
    ASSERT_TRUE(std::isfinite(sut.sum));

    EXPECT_FALSE(isfinite(sut));
}

constexpr auto added_state_is_finite_at_compile_time() -> bool
{
    auto sut = compensated_accumulator_t<float_t>{};
    sut += 1.0;
    sut += 0x1p-60;
    return isfinite(sut);
}
static_assert(added_state_is_finite_at_compile_time());

} // namespace
} // namespace crv
