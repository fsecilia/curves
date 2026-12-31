// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <quadmath.h>
#include <utility>

namespace std {

#if defined CRV_POLYFILL_FLOAT128_OSTREAM_INSERTER
auto operator<<(std::ostream& out, float128_t src) -> std::ostream&
{
    // determine format specifier from stream flags
    auto specifier = 'g';
    auto const flags = out.flags();
    if (flags & std::ios_base::fixed) { specifier = 'f'; }
    else if (flags & std::ios_base::scientific) { specifier = 'e'; }

    // build format string dynamically based on specifier and precision
    std::array<char, 64> format;
    auto const precision = std::max(0ll, static_cast<long long>(out.precision()));
    auto const format_length = std::snprintf(format.data(), format.size(), //
        "%%.%lldQ%c", precision, specifier);

    // if there's something wrong the the format string or precision, use a default
    if (format_length < 0 || static_cast<size_t>(format_length) >= format.size())
    {
        std::snprintf(format.data(), format.size(), "%%.6Qg");
    }

    // write float using format string
    std::array<char, 128> buffer;
    auto const intended_length
        = static_cast<std::streamsize>(quadmath_snprintf(buffer.data(), buffer.size(), format.data(), src));
    auto const actual_length = std::min(intended_length, std::ssize(buffer) - 1);
    if (actual_length > 0) out.write(buffer.data(), actual_length);

    return out;
}
#endif

} // namespace std

#if defined CRV_POLYFILL_FLOAT128_FORMATTER

namespace crv {
namespace {

/// chooses fixed notation unless scientific is shorter, as std::to_chars does
///
/// The value is an integer of digit_count digits, scaled by 10^exponent.
constexpr auto prefers_fixed(int digit_count, int exponent) noexcept -> bool
{
    // scientific notation has no decimal point to write when there is only 1 digit
    auto const point_length = digit_count > 1 ? 1 : 0;
    return -(digit_count + 2 + point_length) <= exponent && exponent <= 4 + point_length;
}

} // namespace

auto to_chars(char* first, char* last, std::float128_t src) noexcept -> std::to_chars_result
{
    // this many significant digits always convert back to the same value, so they need no check
    static constexpr auto max_digits = FLT128_DIG + 3;

    // sign + max_digits + point + 'e' + exponent sign + 4 exponent digits + null = 45
    std::array<char, 64> buffer;

    auto length = 0;
    if (finiteq(src))
    {
        auto digit_count = 0;
        do
        {
            ++digit_count;
            length = quadmath_snprintf(buffer.data(), buffer.size(), "%.*Qe", digit_count - 1, src);
        } while (digit_count < max_digits && strtoflt128(buffer.data(), nullptr) != src);

        auto const exponent = std::atoi(std::strchr(buffer.data(), 'e') + 1) - (digit_count - 1);
        if (prefers_fixed(digit_count, exponent))
        {
            length = quadmath_snprintf(buffer.data(), buffer.size(), "%.*Qf", std::max(0, -exponent), src);
        }
    }
    else
    {
        length = quadmath_snprintf(buffer.data(), buffer.size(), "%Qf", src);
    }
    assert(0 < length && std::cmp_less(length, buffer.size()));

    if (length > last - first) return {last, std::errc::value_too_large};
    return {std::copy_n(buffer.data(), length, first), std::errc{}};
}

} // namespace crv

#endif
