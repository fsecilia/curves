// SPDX-License-Identifier: MIT

/// \file
/// \brief 128-bit floating point support
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#if defined CRV_FEATURE_FLOAT_128

#include <quadmath.h>
#include <stdfloat>

#if defined CRV_POLYFILL_FLOAT128_OSTREAM_INSERTER
#include <ostream>
#endif

#if defined CRV_POLYFILL_FLOAT128_FORMATTER
#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <format>
#include <system_error>
#endif

#if !defined __STDCPP_FLOAT128_T__

using float128_t = __float128;

namespace std {

using ::float128_t;

#if defined CRV_POLYFILL_FLOAT128_ATAN
inline auto atan(float128_t src) noexcept -> float128_t
{
    return atanq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_CBRT
inline auto cbrt(float128_t src) noexcept -> float128_t
{
    return cbrtq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_ERF
inline auto erf(float128_t src) noexcept -> float128_t
{
    return erfq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_EXP
inline auto exp(float128_t src) noexcept -> float128_t
{
    return expq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_EXP2
inline auto exp2(float128_t src) noexcept -> float128_t
{
    return exp2q(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_EXPM1
inline auto expm1(float128_t src) noexcept -> float128_t
{
    return expm1q(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_FREXP
inline auto frexp(float128_t src, int* exponent) noexcept -> float128_t
{
    return frexpq(src, exponent);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_ISFINITE
inline auto isfinite(float128_t src) noexcept -> bool
{
    return finiteq(src) != 0;
}
#endif

#if defined CRV_POLYFILL_FLOAT128_ISINF
inline auto isinf(float128_t src) noexcept -> bool
{
    return isinfq(src) != 0;
}
#endif

#if defined CRV_POLYFILL_FLOAT128_ISNAN
inline auto isnan(float128_t src) noexcept -> bool
{
    return isnanq(src) != 0;
}
#endif

#if defined CRV_POLYFILL_FLOAT128_LDEXP
inline auto ldexp(float128_t src, int exponent) noexcept -> float128_t
{
    return ldexpq(src, exponent);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_LLRINT
inline auto llrint(float128_t src) noexcept -> long long int
{
    return llrintq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_LLROUND
inline auto llround(float128_t src) noexcept -> long long int
{
    return llroundq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_LOG
inline auto log(float128_t src) noexcept -> float128_t
{
    return logq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_LOG2
inline auto log2(float128_t src) noexcept -> float128_t
{
    return log2q(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_NEARBYINT
inline auto nearbyint(float128_t src) noexcept -> float128_t
{
    return nearbyintq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_NEXTAFTER
inline auto nextafter(float128_t from, float128_t toward) noexcept -> float128_t
{
    return nextafterq(from, toward);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_POW
inline auto pow(float128_t src, float128_t exponent) noexcept -> float128_t
{
    return powq(src, exponent);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_REAL
inline auto real(float128_t src) noexcept -> float128_t
{
    return src;
}
#endif

#if defined CRV_POLYFILL_FLOAT128_RINT
inline auto rint(float128_t src) noexcept -> float128_t
{
    return rintq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_ROUND
inline auto round(float128_t src) noexcept -> float128_t
{
    return roundq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_SQRT
inline auto sqrt(float128_t src) noexcept -> float128_t
{
    return sqrtq(src);
}
#endif

#if defined CRV_POLYFILL_FLOAT128_TANH
inline auto tanh(float128_t src) noexcept -> float128_t
{
    return tanhq(src);
}
#endif

} // namespace std

#endif // #if !defined __STDCPP_FLOAT128_T__

#if defined CRV_POLYFILL_FLOAT128_FORMATTER

namespace crv {

/// writes the fewest significant digits that convert back to the same value
///
/// This follows std::to_chars: it writes no null terminator, chooses between fixed and scientific notation by the same
/// rule, and reports std::errc::value_too_large if the text does not fit. It differs in 2 ways. Some powers of 2 get
/// more digits than they need, and the decimal point comes from the program's current locale.
///
/// This is defined even if the library has its own overload, so tests can hold both to the same results.
auto to_chars(char* first, char* last, std::float128_t src) noexcept -> std::to_chars_result;

} // namespace crv

#if !defined __STDCPP_FLOAT128_T__

/// formats float128_t for diagnostics
///
/// Only an empty format specification is supported. Any other is a compile error rather than being ignored.
template <> struct std::formatter<float128_t, char>
{
    constexpr auto parse(std::format_parse_context& context) const -> std::format_parse_context::iterator
    {
        auto const specification = context.begin();
        if (specification != context.end() && *specification != '}')
        {
            throw std::format_error{"float128_t supports only an empty format specification"};
        }
        return specification;
    }

    template <typename context_t> auto format(float128_t src, context_t& context) const -> context_t::iterator
    {
        // the longest text is 44 characters
        std::array<char, 64> buffer;
        auto const result = crv::to_chars(buffer.data(), buffer.data() + buffer.size(), src);
        assert(result.ec == std::errc{});
        return std::ranges::copy(buffer.data(), result.ptr, context.out()).out;
    }
};

#endif // #if !defined __STDCPP_FLOAT128_T__

#endif // #if defined CRV_POLYFILL_FLOAT128_FORMATTER

namespace std {

#if defined CRV_POLYFILL_FLOAT128_OSTREAM_INSERTER
auto operator<<(std::ostream& out, float128_t src) -> std::ostream&;
#endif

} // namespace std

namespace crv {

using std::float128_t;

} // namespace crv

#endif
