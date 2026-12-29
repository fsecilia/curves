// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "smooth_gain.hpp"
#include <crv/model/curves/concepts.hpp>
#include <crv/model/curves/test.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <limits>
#include <numbers>

namespace crv::model::curves {
namespace {

using real_t = float_t;
using params_t = smooth_gain_params_t<real_t>;
using sut_t = smooth_gain_t<real_t>;

static_assert(is_curve<sut_t, real_t>);

struct smooth_gain_test_t : Test
{
    static constexpr auto g_t = real_t{2.0 / 3.0};
    static constexpr auto g_f = real_t{1.5};
    static constexpr auto v_50 = real_t{5};
    static constexpr auto elasticity = real_t{1};
    static constexpr auto tangent = real_t{1.3};
    static constexpr auto tolerance = real_t{1e-12};

    params_t const params{g_t, g_f, v_50, elasticity};
    sut_t const sut = sut_t::construct(params).value();
};

TEST_F(smooth_gain_test_t, returns_tracking_gain_at_origin)
{
    EXPECT_EQ(sut(real_t{0}), g_t);
}

TEST_F(smooth_gain_test_t, origin_derivative_is_zero)
{
    EXPECT_EQ(sut(jet_t<real_t>{real_t{0}, tangent}).df, real_t{0});
}

TEST_F(smooth_gain_test_t, reaches_geometric_gain_midpoint_at_v50)
{
    EXPECT_NEAR(sut(v_50), std::sqrt(g_t * g_f), tolerance);
}

TEST_F(smooth_gain_test_t, reaches_authored_peak_elasticity_at_v50)
{
    auto const y = sut(jet_t<real_t>{v_50, tangent});
    auto const actual = v_50 * y.df / (y.f * tangent);

    EXPECT_NEAR(actual, elasticity, tolerance);
}

TEST_F(smooth_gain_test_t, matches_naka_rushton_log_gain_form)
{
    auto const x = real_t{2} * v_50;
    auto const log_gain_delta = std::log(g_f / g_t);
    auto const k = real_t{4} * elasticity / log_gain_delta;
    auto const z_to_k = std::pow(x / v_50, k);
    auto const transition = z_to_k / (real_t{1} + z_to_k);
    auto const expected = g_t * std::exp(log_gain_delta * transition);

    EXPECT_NEAR(sut(x), expected, tolerance);
}

TEST_F(smooth_gain_test_t, zero_tangent_propagates_zero_derivative)
{
    EXPECT_EQ(sut(jet_t<real_t>{v_50, real_t{0}}).df, real_t{0});
}

TEST_F(smooth_gain_test_t, largest_finite_input_evaluates_finitely)
{
    EXPECT_TRUE(std::isfinite(sut(std::numeric_limits<real_t>::max())));
}

TEST_F(smooth_gain_test_t, smallest_positive_jet_evaluates_finitely)
{
    auto const x = std::nextafter(real_t{0}, real_t{1});
    auto const y = sut(jet_t<real_t>{x, tangent});

    EXPECT_TRUE(std::isfinite(y.f) && std::isfinite(y.df));
}

TEST_F(smooth_gain_test_t, input_domain_starts_at_zero)
{
    EXPECT_EQ(sut.input_domain().first(), real_t{0});
}

TEST_F(smooth_gain_test_t, input_domain_ends_at_largest_finite_value)
{
    EXPECT_EQ(sut.input_domain().last(), std::numeric_limits<real_t>::max());
}

TEST_F(smooth_gain_test_t, has_no_interior_critical_points)
{
    EXPECT_TRUE(sut.critical_points().empty());
}

TEST_F(smooth_gain_test_t, config_converts_to_params)
{
    auto const config = smooth_gain_config_t{
        .g_t{"g_t", 0.75},
        .g_f{"g_f", 3.0},
        .v_50{"v_50", 12.0},
        .elasticity{"elasticity", 1.25},
    };

    EXPECT_EQ(to_params<real_t>(config), (params_t{0.75, 3.0, 12.0, 1.25}));
}

//
// construction
//

struct smooth_gain_admission_t
{
    char const* name;
    smooth_gain_params_t<float_t> params;
};

struct smooth_gain_admission_test_t : TestWithParam<smooth_gain_admission_t>
{
    using sut_t = smooth_gain_t<float_t>;
};

TEST_P(smooth_gain_admission_test_t, constructs_curve_from_tracking_gain)
{
    auto const& params = GetParam().params;
    auto const result = sut_t::construct(params);
    ASSERT_TRUE(result);
    EXPECT_EQ((*result)(0.0), params.g_t);
}

smooth_gain_admission_t const smooth_gain_admissions[] = {
    {"unit_hill_exponent", {1.0, std::numbers::e, 5.0, 0.25}},
    {"fractional_hill_exponent", {0.2, 5.0, 0.5, 0.5}},
    {"smallest_elasticity", {2.0 / 3.0, 1.5, 5.0, std::numeric_limits<float_t>::denorm_min()}},
    {"largest_midpoint", {2.0 / 3.0, 1.5, std::numeric_limits<float_t>::max(), 1.0}},
    {"widest_gain_ratio", {std::numeric_limits<float_t>::denorm_min(), std::numeric_limits<float_t>::max(), 5.0, 1.0}},
};
INSTANTIATE_TEST_SUITE_P(params, smooth_gain_admission_test_t, ValuesIn(smooth_gain_admissions),
    test_name_generator_t<smooth_gain_admission_t>{});

struct smooth_gain_rejection_t
{
    char const* name;
    smooth_gain_params_t<float_t> params;
    smooth_gain_error_t error;
};

struct smooth_gain_rejection_test_t : Test, WithParamInterface<smooth_gain_rejection_t>
{
    using sut_t = smooth_gain_t<float_t>;
};

TEST_P(smooth_gain_rejection_test_t, reports_reason)
{
    auto const result = sut_t::construct(GetParam().params);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), GetParam().error);
}

auto smooth_gain_rejections() -> std::vector<smooth_gain_rejection_t>
{
    using limits_t = std::numeric_limits<float_t>;
    using enum smooth_gain_error_t;
    auto constexpr nan = limits_t::quiet_NaN();
    auto constexpr inf = limits_t::infinity();
    auto constexpr max = limits_t::max();
    auto constexpr denorm_min = limits_t::denorm_min();

    return {
        {"g_t_nan", {nan, 1.5, 5.0, 1.0}, g_t_not_finite},
        {"g_t_infinity", {inf, 1.5, 5.0, 1.0}, g_t_not_finite},
        {"g_t_zero", {0.0, 1.5, 5.0, 1.0}, g_t_not_positive},
        {"g_t_negative", {-1.0, 1.5, 5.0, 1.0}, g_t_not_positive},
        {"g_f_nan", {0.5, nan, 5.0, 1.0}, g_f_not_finite},
        {"g_f_infinity", {0.5, inf, 5.0, 1.0}, g_f_not_finite},
        {"equal_gains", {1.5, 1.5, 5.0, 1.0}, g_f_not_above_g_t},
        {"reversed_gains", {1.5, 0.5, 5.0, 1.0}, g_f_not_above_g_t},
        {"v_50_nan", {0.5, 1.5, nan, 1.0}, v_50_not_finite},
        {"v_50_infinity", {0.5, 1.5, inf, 1.0}, v_50_not_finite},
        {"v_50_zero", {0.5, 1.5, 0.0, 1.0}, v_50_not_positive},
        {"v_50_smallest_negative", {0.5, 1.5, -denorm_min, 1.0}, v_50_not_positive},
        {"elasticity_nan", {0.5, 1.5, 5.0, nan}, elasticity_not_finite},
        {"elasticity_infinity", {0.5, 1.5, 5.0, inf}, elasticity_not_finite},
        {"elasticity_zero", {0.5, 1.5, 5.0, 0.0}, elasticity_not_positive},
        {"hill_exponent_overflows", {0.5, 1.5, 5.0, max}, hill_exponent_not_finite},
        // these gains differ by less than the rounding error of their logarithms
        {"adjacent_gains_share_logarithm", {1e300, std::nextafter(1e300, inf), 5.0, 1.0}, hill_exponent_not_finite},
        {"hill_exponent_underflows", {1e-300, 1e300, 5.0, denorm_min}, hill_exponent_not_positive},
    };
}
INSTANTIATE_TEST_SUITE_P(params, smooth_gain_rejection_test_t, ValuesIn(smooth_gain_rejections()),
    test_name_generator_t<smooth_gain_rejection_t>{});

} // namespace
} // namespace crv::model::curves
