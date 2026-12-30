// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/math/inverse.hpp>
#include <crv/math/limits.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <cmath>
#include <complex>
#include <format>
#include <gmock/gmock.h>
#include <sstream>
#include <string>

namespace crv {
namespace {

enum class format_flags_t
{
    none = 0,
    fixed = std::ios_base::fixed,
    scientific = std::ios_base::scientific,
};

struct param_t
{
    format_flags_t format_flags;
    std::streamsize precision;
    float128_t input;
    std::string expected;
};

struct float128_test_t : TestWithParam<param_t>
{
    format_flags_t format_flags = GetParam().format_flags;
    std::streamsize precision = GetParam().precision;
    float128_t input = GetParam().input;
    std::string expected = GetParam().expected;
};

TEST_P(float128_test_t, result)
{
    std::ostringstream out;
    out.flags(static_cast<std::ios_base::fmtflags>(format_flags));
    out.precision(precision);
    out << GetParam().input;
    auto const actual = out.str();

    EXPECT_EQ(expected, actual);
}

using limits = std::numeric_limits<float128_t>;
constexpr auto inf = limits::infinity();
constexpr auto qnan = limits::quiet_NaN();

param_t const float128_test_params[] = {
    {format_flags_t::none, 6, 0.0Q, "0"},
    {format_flags_t::none, 6, -0.0Q, "-0"},
    {format_flags_t::none, 6, 1.5Q, "1.5"},
    {format_flags_t::none, 6, -1.5Q, "-1.5"},

    {format_flags_t::fixed, 2, 3.14159Q, "3.14"},
    {format_flags_t::fixed, 0, 3.99Q, "4"},
    {format_flags_t::fixed, 4, 0.0001Q, "0.0001"},

    {format_flags_t::scientific, 2, 123.456Q, "1.23e+02"},
    {format_flags_t::scientific, 3, 0.01234Q, "1.234e-02"},

    {format_flags_t::none, 6, inf, "inf"},
    {format_flags_t::none, 6, -inf, "-inf"},
    {format_flags_t::none, 6, qnan, "nan"},

    {format_flags_t::scientific, 2, limits::max(), "1.19e+4932"},
    {format_flags_t::scientific, 2, limits::lowest(), "-1.19e+4932"},
    {format_flags_t::scientific, 2, limits::min(), "3.36e-4932"},
    {format_flags_t::scientific, 2, limits::denorm_min(), "6.48e-4966"},

    {format_flags_t::none, 35, 3.14159265358979323846264338327950288Q, "3.1415926535897932384626433832795028"},

    {format_flags_t::none, 100, limits::max(),
        "1.189731495357231765085759326628007016196469052641694045529698884212163579755312392324974012848462074e+4932"},
    {format_flags_t::none, 100, limits::lowest(),
        "-1.189731495357231765085759326628007016196469052641694045529698884212163579755312392324974012848462074e+4932"},
    {format_flags_t::none, 100, limits::min(),
        "3.362103143112093506262677817321752602598079344846471240108827229808742699390728967043092706365056223e-4932"},
    {format_flags_t::none, 100, limits::denorm_min(),
        "6.47517511943802511092443895822764655249956933803468100968988438919703954012411937101767149127664994e-4966"},
};
INSTANTIATE_TEST_SUITE_P(cases, float128_test_t, ValuesIn(float128_test_params));

TEST(float128_isfinite_test_t, accepts_finite_value)
{
    EXPECT_TRUE(std::isfinite(float128_t{1}));
}

TEST(float128_isfinite_test_t, rejects_infinity)
{
    EXPECT_FALSE(std::isfinite(inf));
}

TEST(float128_isfinite_test_t, rejects_nan)
{
    EXPECT_FALSE(std::isfinite(qnan));
}

static_assert(detail::inverse::is_supported_float<float128_t>);

TEST(float128_representable_order_test_t, orders_values_across_zero)
{
    auto const denorm = limits::denorm_min();
    auto const negative_key = detail::inverse::to_key(-denorm);
    auto const zero_key = detail::inverse::to_key(float128_t{0});
    auto const positive_key = detail::inverse::to_key(denorm);

    EXPECT_EQ(negative_key + 1, zero_key);
    EXPECT_EQ(zero_key + 1, positive_key);
}

TEST(float128_representable_order_test_t, first_true_search_crosses_zero)
{
    auto const denorm = limits::denorm_min();
    EXPECT_EQ(bisect_first_true_t{}(-denorm, denorm, [](float128_t input) noexcept { return input >= float128_t{0}; }),
        float128_t{0});
}

TEST(float128_test_nextafter_t, nextafter_uses_float128_polyfill)
{
    auto const from = float128_t{1};
    auto const toward = float128_t{2};

    EXPECT_EQ(std::nextafter(from, toward), nextafterq(from, toward));
}

TEST(float128_classification_test_t, isinf_accepts_only_infinity)
{
    EXPECT_THAT(
        (std::array{std::isinf(-inf), std::isinf(limits::max()), std::isinf(qnan)}), ElementsAre(true, false, false));
}

TEST(float128_classification_test_t, isnan_accepts_only_nan)
{
    EXPECT_THAT(
        (std::array{std::isnan(qnan), std::isnan(inf), std::isnan(float128_t{0})}), ElementsAre(true, false, false));
}

TEST(float128_real_test_t, returns_its_argument_unrounded)
{
    EXPECT_EQ(std::real(limits::epsilon() + float128_t{1}), limits::epsilon() + float128_t{1});
}

// --------------------------------------------------------------------------------------------------------------------
// elementary functions
// --------------------------------------------------------------------------------------------------------------------

struct float128_function_test_case_t
{
    char const* name;
    float128_t (*function)(float128_t);
    float128_t (*expected)(float128_t);
};

struct float128_function_test_t : TestWithParam<float128_function_test_case_t>
{
    // 0.3 is not exact in any binary format, so narrowing it changes every result here far more than the tolerance
    static constexpr auto input = 0.3Q;
    static constexpr auto tolerance = 4 * limits::epsilon();
};

// a library's own overloads need not round exactly as libquadmath does
TEST_P(float128_function_test_t, preserves_float128_precision)
{
    auto const expected = GetParam().expected(input);
    EXPECT_LE(fabsq(GetParam().function(input) - expected), tolerance * fabsq(expected));
}

float128_function_test_case_t const float128_function_test_cases[] = {
    {"atan", [](float128_t x) -> float128_t { return std::atan(x); },
        [](float128_t x) -> float128_t { return atanq(x); }},
    {"cbrt", [](float128_t x) -> float128_t { return std::cbrt(x); },
        [](float128_t x) -> float128_t { return cbrtq(x); }},
    {"erf", [](float128_t x) -> float128_t { return std::erf(x); }, [](float128_t x) -> float128_t { return erfq(x); }},
    {"exp", [](float128_t x) -> float128_t { return std::exp(x); }, [](float128_t x) -> float128_t { return expq(x); }},
    {"log", [](float128_t x) -> float128_t { return std::log(x); }, [](float128_t x) -> float128_t { return logq(x); }},
    {"tanh", [](float128_t x) -> float128_t { return std::tanh(x); },
        [](float128_t x) -> float128_t { return tanhq(x); }},
};
INSTANTIATE_TEST_SUITE_P(cases, float128_function_test_t, ValuesIn(float128_function_test_cases),
    test_name_generator_t<float128_function_test_case_t>{});

// --------------------------------------------------------------------------------------------------------------------
// std::format
// --------------------------------------------------------------------------------------------------------------------

struct float128_format_test_case_t
{
    char const* name;
    float128_t input;
    char const* expected;
};

struct float128_format_test_t : TestWithParam<float128_format_test_case_t>
{};

TEST_P(float128_format_test_t, writes_shortest_digits)
{
    EXPECT_EQ(std::format("[{}]", GetParam().input), GetParam().expected);
}

float128_format_test_case_t const float128_format_test_cases[] = {
    {"zero", 0.0Q, "[0]"},
    {"negative_zero", -0.0Q, "[-0]"},
    {"exact", -1.5Q, "[-1.5]"},
    {"inexact", 0.1Q, "[0.1]"},
    {"infinity", -inf, "[-inf]"},
    {"nan", qnan, "[nan]"},
};
INSTANTIATE_TEST_SUITE_P(cases, float128_format_test_t, ValuesIn(float128_format_test_cases),
    test_name_generator_t<float128_format_test_case_t>{});

TEST(float128_format_round_trip_test_t, preserves_a_value_that_needs_every_digit)
{
    auto const value = float128_t{1} + limits::epsilon();
    EXPECT_EQ(strtoflt128(std::format("{}", value).c_str(), nullptr), value);
}

struct float128_expm1_test_t : Test
{
    using scalar_t = float128_t;

    // expm1(x) = x + x^2/2 + x^3/6 + ...
    //
    // At x = 2^-100, the first two terms need 102 bits and the third is below half an ulp, so their sum is the
    // correctly rounded float128 result. Narrowing to float64 or evaluating exp(x) - 1 loses the second term.
    static constexpr auto input = scalar_t{0x1p-100Q};
    static constexpr auto expected = scalar_t{0x1p-100Q} + scalar_t{0x1p-201Q};
};

TEST_F(float128_expm1_test_t, preserves_float128_precision)
{
    EXPECT_EQ(std::expm1(input), expected);
}

TEST_F(float128_expm1_test_t, agrees_with_libquadmath)
{
    EXPECT_EQ(std::expm1(input), expm1q(input));
}

// the input is outside the float64 range, and its significand does not fit in float64
struct float128_frexp_test_t : Test
{
    using scalar_t = float128_t;

    static constexpr auto expected_significand = (scalar_t{1} + limits::epsilon()) / 2;
    static constexpr auto expected_exponent = limits::max_exponent;

    int exponent = 0;
    scalar_t significand = std::frexp(ldexpq(expected_significand, expected_exponent), &exponent);
};

TEST_F(float128_frexp_test_t, preserves_float128_significand)
{
    EXPECT_EQ(significand, expected_significand);
}

TEST_F(float128_frexp_test_t, returns_float128_exponent)
{
    EXPECT_EQ(exponent, expected_exponent);
}

} // namespace
} // namespace crv
