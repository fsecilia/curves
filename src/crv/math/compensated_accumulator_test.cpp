// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "compensated_accumulator.hpp"
#include <crv/math/limits.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>
#include <vector>

namespace crv {
namespace {

// --------------------------------------------------------------------------------------------------------------------
// summation
// --------------------------------------------------------------------------------------------------------------------

struct compensated_accumulator_test_t : Test
{
    // float32_t makes rounding error observable within a practical number of additions. float64_t would need far more
    // additions to drift, which would hide the behavior under test. float64_t is wide enough to hold the references
    // exactly.
    using scalar_t = float32_t;
    using reference_t = float64_t;
    using sut_t = compensated_accumulator_t<scalar_t>;

    static constexpr auto iterations = int_t{1'000'000};
};

TEST_F(compensated_accumulator_test_t, sums_normally)
{
    auto sut = sut_t{};

    for (auto i = int_t{0}; i < iterations; ++i) sut += static_cast<scalar_t>(i);

    // the exact sum is an integer, so this rounds it only once
    EXPECT_EQ(static_cast<scalar_t>(iterations * (iterations - 1) / 2), static_cast<scalar_t>(sut));
}

TEST_F(compensated_accumulator_test_t, catches_vanishing_updates)
{
    auto const large_value = scalar_t{1.0};
    auto const small_value = std::numeric_limits<scalar_t>::epsilon() / 10;

    auto plain_sum = large_value;
    auto sut = sut_t{large_value};
    for (auto i = int_t{0}; i < iterations; ++i)
    {
        plain_sum += small_value;
        sut += small_value;
    }
    ASSERT_EQ(plain_sum, large_value);

    // The product has 38 significant bits and the sum 45, so both are exact in float64_t, and the result is rounded
    // only once.
    auto const expected = static_cast<scalar_t>(reference_t{large_value} + reference_t{small_value} * iterations);
    EXPECT_EQ(expected, static_cast<scalar_t>(sut));
}

// --------------------------------------------------------------------------------------------------------------------
// conversion
//
// These cases distinguish converting to the sum alone from adding the compensation back in. Each expected value was
// derived with exact rational arithmetic. Where the conventional result is not the correctly rounded exact sum, the
// comment says so; conventional Kahan summation does not promise that.
// --------------------------------------------------------------------------------------------------------------------

TEST_F(compensated_accumulator_test_t, converts_to_sum_alone)
{
    auto const sut = sut_t{.sum = scalar_t{1}, .compensation = scalar_t{2}};

    EXPECT_EQ(scalar_t{1}, static_cast<scalar_t>(sut));
}

struct compensated_accumulator_conversion_case_t
{
    char const* name;
    std::vector<float_t> values;
    float_t expected;
};

struct compensated_accumulator_conversion_test_t : TestWithParam<compensated_accumulator_conversion_case_t>
{
    using scalar_t = float_t;
    using sut_t = compensated_accumulator_t<scalar_t>;
};

TEST_P(compensated_accumulator_conversion_test_t, converts_states_reached_by_adding)
{
    auto sut = sut_t{};
    for (auto const value : GetParam().values) sut += value;

    EXPECT_EQ(GetParam().expected, static_cast<scalar_t>(sut));
}

// clang-format off
compensated_accumulator_conversion_case_t const compensated_accumulator_conversion_cases[] = {
    // Exact: 1 + 2^-53, a tie that rounds to 1. The compensation is -2^-53, so adding it back gives 1 - 2^-53.
    {"small_contribution_rounding_to_even", {1.0, 0x1p-53}, 1.0},

    // Exact: 1 + 2^-53 again, now reached through a nonzero compensation, -2^-54, that the second addition carries.
    // Adding the final compensation back gives 1 - 2^-53.
    {"small_contributions_carried_by_compensation", {1.0, 0x1p-54, 0x1p-54}, 1.0},

    // Exact: 1 + 2^-52. A plain sum loses both halves, and the compensation of the second carries them into the third.
    // The final compensation is zero, so both conversions agree.
    {"small_contributions_recovered", {1.0, 0x1p-53, 0x1p-53}, 0x1.0000000000001p+0},

    // Exact: 2 + 5 * 2^-54, which rounds to 2 + 2^-51. The carried compensation is absorbed when it is subtracted from
    // 1 + 2^-52, so the conventional result is 2, within a unit of the exact sum. Adding the final compensation back
    // gives 2 - 2^-52, further away.
    {"accumulation_not_correctly_rounded", {1.0, 0x1p-54, 0x1.0000000000001p+0}, 2.0},

    // Exact: 2^-53. A plain sum loses it, but the compensation carries it past the cancellation. The final compensation
    // is zero, so both conversions agree.
    {"signed_cancellation_recovers_small_contribution", {1.0, 0x1p-53, -1.0}, 0x1p-53},

    // Exact: -1/2. Adding the final compensation back gives -1/2 + 2^-54.
    {"signed_cancellation", {0x1p-54, 1.5, -2.0, -0x1p-54}, -0.5},

    // Exact: -1/2 + 2^-54, which is representable. Adding 1.5 rounds the first value away, and computing that rounding
    // error rounds as well, so the compensation stays zero and the first value is lost. The result is -1/2. Adding the
    // final compensation back happens to give the exact sum here; the cases above show that it does not in general.
    {"signed_cancellation_not_correctly_rounded", {0x1p-53, 1.5, -2.0, -0x1p-54}, -0.5},

    // Exact: 2. The error bound is relative to the magnitudes of the terms, not the total, so both ones are lost to
    // 2^100: the first when its own rounding error rounds away, and the second when the compensation it leaves is
    // absorbed by -2^100. The final compensation is zero, so both conversions agree. The class documentation cites this
    // example.
    {"cancellation_loses_small_terms", {1.0, 0x1p100, 1.0, -0x1p100}, 0.0},
};
// clang-format on
INSTANTIATE_TEST_SUITE_P(sums, compensated_accumulator_conversion_test_t,
    ValuesIn(compensated_accumulator_conversion_cases),
    test_name_generator_t<compensated_accumulator_conversion_case_t>{});

constexpr auto converts_at_compile_time() -> bool
{
    auto sut = compensated_accumulator_t<float_t>{};
    sut += 1.0;
    sut += 0x1p-53;
    return static_cast<float_t>(sut) == 1.0;
}
static_assert(converts_at_compile_time());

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

// The conversion does not hide the overflow behind a NaN. It reports the sum, which is the rounded exact total, and
// only classification shows that the state is unusable.
TEST_F(compensated_accumulator_added_classification_test_t, overflowed_compensation_converts_to_finite_sum)
{
    sut += total;
    sut += max_value;

    EXPECT_EQ(scalar_t{0x1.44ff8614afa8ap+1023}, static_cast<scalar_t>(sut));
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
