// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace crv::performance {

/// text stored in place, so that its owner can be trivially copyable
template <std::size_t t_capacity>
    requires(t_capacity >= 3)
class fixed_text_t
{
public:
    static constexpr auto capacity = t_capacity;

    constexpr fixed_text_t() noexcept = default;

    /// copies the text, and ends it with an ellipsis if it does not fit
    explicit constexpr fixed_text_t(std::string_view text) noexcept : size_{std::min(text.size(), capacity)}
    {
        std::ranges::copy(text.substr(0, size_), text_.begin());
        if (text.size() > capacity) std::ranges::fill(text_.end() - 3, text_.end(), '.');
    }

    constexpr auto view() const noexcept -> std::string_view { return {text_.data(), size_}; }

private:
    std::array<char, capacity> text_{};
    std::size_t size_ = 0;
};

} // namespace crv::performance
