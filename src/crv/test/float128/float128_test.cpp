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

struct float128_text_test_case_t
{
    char const* name;
    float128_t input;
    char const* expected;
};

float128_text_test_case_t const float128_text_test_cases[] = {
    {"zero", 0.0Q, "0"},
    {"negative_zero", -0.0Q, "-0"},
    {"exact", -1.5Q, "-1.5"},
    {"inexact", 0.1Q, "0.1"},

    // fixed notation is used unless scientific is shorter, and scientific is 1 character shorter without a point
    {"one_digit_smallest_fixed", 0.001Q, "0.001"},
    {"one_digit_largest_small_scientific", 0.0001Q, "1e-04"},
    {"one_digit_largest_fixed", 10000.0Q, "10000"},
    {"one_digit_smallest_large_scientific", 100000.0Q, "1e+05"},
    {"two_digits_smallest_fixed", 0.00012Q, "0.00012"},
    {"two_digits_largest_small_scientific", 0.000012Q, "1.2e-05"},
    {"two_digits_largest_fixed", 1200000.0Q, "1200000"},
    {"two_digits_smallest_large_scientific", 12000000.0Q, "1.2e+07"},

    // fixed notation writes an integer exactly, even if fewer digits would convert back
    {"integer_beyond_precision", 0x1p+120Q, "1329227995784915872903807060280344576"},

    {"successor_of_one", 1.0Q + limits::epsilon(), "1.0000000000000000000000000000000002"},

    // needs every digit, the sign, and the widest exponent, so no other text is longer
    {"longest", -0x1.fd2c89f8c49db9da6c46f0e08d82p+14476Q, "-1.02057157643748855109641549839833235e+4358"},

    {"max", limits::max(), "1.189731495357231765085759326628007e+4932"},
    {"smallest_normal", limits::min(), "3.3621031431120935062626778173217526e-4932"},
    {"smallest_subnormal", limits::denorm_min(), "6e-4966"},

    {"infinity", inf, "inf"},
    {"negative_infinity", -inf, "-inf"},
    {"nan", qnan, "nan"},
    {"negative_nan", -qnan, "-nan"},
};

// tests the library's own formatter where there is one, which confirms that the polyfill is held to the same results
struct float128_format_test_t : TestWithParam<float128_text_test_case_t>
{};

TEST_P(float128_format_test_t, writes_shortest_text)
{
    EXPECT_EQ(std::format("[{}]", GetParam().input), std::format("[{}]", GetParam().expected));
}

INSTANTIATE_TEST_SUITE_P(cases, float128_format_test_t, ValuesIn(float128_text_test_cases),
    test_name_generator_t<float128_text_test_case_t>{});

// a library's own formatter supports more than the polyfill does
#if !defined __STDCPP_FLOAT128_T__
TEST(float128_format_specification_test_t, polyfill_rejects_nonempty_specification)
{
    auto const value = float128_t{1.5};
    EXPECT_THAT([&] { static_cast<void>(std::vformat("{:.3}", std::make_format_args(value))); },
        ThrowsMessage<std::format_error>("float128_t supports only an empty format specification"));
}
#endif

// --------------------------------------------------------------------------------------------------------------------
// to_chars
// --------------------------------------------------------------------------------------------------------------------

struct float128_to_chars_test_t : Test
{
    static constexpr auto unwritten = '#';

    // wider than any result, so writes past the reported end are visible
    std::string buffer = std::string(64, unwritten);

    /// offers only the first size characters of the buffer
    auto write(float128_t src, std::ptrdiff_t size) -> std::to_chars_result
    {
        return crv::to_chars(buffer.data(), buffer.data() + size, src);
    }
};

static_assert(noexcept(crv::to_chars(nullptr, nullptr, float128_t{})));

TEST_F(float128_to_chars_test_t, exact_fit_succeeds)
{
    EXPECT_EQ(write(-1.5Q, 4), (std::to_chars_result{buffer.data() + 4, std::errc{}}));
}

TEST_F(float128_to_chars_test_t, exact_fit_writes_no_terminator)
{
    write(-1.5Q, 4);
    EXPECT_EQ(buffer, "-1.5" + std::string(60, unwritten));
}

TEST_F(float128_to_chars_test_t, short_range_reports_value_too_large)
{
    EXPECT_EQ(write(-1.5Q, 3), (std::to_chars_result{buffer.data() + 3, std::errc::value_too_large}));
}

TEST_F(float128_to_chars_test_t, short_range_is_unwritten)
{
    write(-1.5Q, 3);
    EXPECT_EQ(buffer, std::string(64, unwritten));
}

TEST_F(float128_to_chars_test_t, empty_range_reports_value_too_large)
{
    EXPECT_EQ(write(0.0Q, 0), (std::to_chars_result{buffer.data(), std::errc::value_too_large}));
}

struct float128_to_chars_text_test_t : float128_to_chars_test_t, WithParamInterface<float128_text_test_case_t>
{};

TEST_P(float128_to_chars_text_test_t, writes_shortest_text)
{
    auto const result = write(GetParam().input, std::ssize(buffer));
    EXPECT_EQ(std::string(buffer.data(), result.ptr), GetParam().expected);
}

INSTANTIATE_TEST_SUITE_P(cases, float128_to_chars_text_test_t, ValuesIn(float128_text_test_cases),
    test_name_generator_t<float128_text_test_case_t>{});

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
