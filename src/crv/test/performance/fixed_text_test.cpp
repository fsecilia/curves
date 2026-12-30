// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "fixed_text.hpp"
#include <crv/test/test.hpp>
#include <type_traits>

namespace crv::performance {
namespace {

using sut_t = fixed_text_t<5>;

static_assert(std::is_trivially_copyable_v<sut_t>);
static_assert(sut_t{}.view().empty());
static_assert(sut_t{""}.view().empty());
static_assert(sut_t{"abcd"}.view() == "abcd");
static_assert(sut_t{"abcde"}.view() == "abcde");
static_assert(sut_t{"abcdef"}.view() == "ab...");

} // namespace
} // namespace crv::performance
