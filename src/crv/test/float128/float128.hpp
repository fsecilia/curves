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

#if !defined __STDCPP_FLOAT128_T__

using float128_t = __float128;

namespace std {

using ::float128_t;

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

} // namespace std

#endif // #if !defined __STDCPP_FLOAT128_T__

namespace std {

#if defined CRV_POLYFILL_FLOAT128_OSTREAM_INSERTER
auto operator<<(std::ostream& out, float128_t src) -> std::ostream&;
#endif

} // namespace std

namespace crv {

using std::float128_t;

} // namespace crv

#endif
