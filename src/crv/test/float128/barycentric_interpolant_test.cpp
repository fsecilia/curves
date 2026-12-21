// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "float128.hpp"
#include <crv/quadrature/construction/barycentric_interpolant.hpp>
#include <crv/test/test.hpp>
#include <array>

namespace crv::quadrature::construction {
namespace {

struct float128_interpolant_test_t : Test
{
    using scalar_t = float128_t;
    using sample_t = construction::sample_t<scalar_t>;
    using factory_t = barycentric_interpolant_factory_t<scalar_t>;

    factory_t create_model;
};

TEST_F(float128_interpolant_test_t, preserves_variation_below_float64_precision)
{
    auto const delta = std::ldexp(scalar_t{1}, -80);
    auto const samples = std::array{
        sample_t{scalar_t{1}, scalar_t{1}},
        sample_t{scalar_t{2}, scalar_t{1} + delta},
        sample_t{scalar_t{3}, scalar_t{1} + 2 * delta},
    };
    auto const model = create_model(samples);
    ASSERT_TRUE(model.has_value());
    auto const result = (*model)(scalar_t{1.5});
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(*result == scalar_t{1} + delta / 2);
}

} // namespace
} // namespace crv::quadrature::construction
