// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <algorithm>
#include <array>
#include <quadmath.h>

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

#if defined CRV_POLYFILL_FLOAT128_FORMATTER && !defined __STDCPP_FLOAT128_T__

namespace crv {

auto to_shortest_string(float128_t src) -> std::string
{
    // This many significant digits always convert back to the same value, so the search below ends with an exact
    // result. A NaN never compares equal, but it has the same text at every precision.
    static constexpr auto max_digits = FLT128_DIG + 3;

    std::array<char, 64> buffer{};
    for (auto digits = 1; digits <= max_digits; ++digits)
    {
        quadmath_snprintf(buffer.data(), buffer.size(), "%.*Qg", digits, src);
        if (strtoflt128(buffer.data(), nullptr) == src) break;
    }
    return buffer.data();
}

} // namespace crv

#endif
