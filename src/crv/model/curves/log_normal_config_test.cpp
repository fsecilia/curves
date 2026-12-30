// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "log_normal_config.hpp"
#include <crv/math/jet/jet.hpp>
#include <crv/model/curves/test.hpp>
#include <crv/test/test.hpp>
#include <ostream>
#include <string_view>
#include <vector>

namespace crv::model::curves {
namespace {

using real_t = float_t;
using sut_t = log_normal_t<real_t>;
using jet_t = crv::jet_t<real_t>;

auto const df = real_t{1.3};

struct adapter_vector_t
{
    std::string_view name;
    real_t baseline;
    real_t limit;
    real_t acceleration_peak;
    real_t maximum_acceleration;

    friend auto operator<<(std::ostream& out, adapter_vector_t const& src) -> std::ostream&
    {
        return out << "{baseline = " << src.baseline << ", limit = " << src.limit
                   << ", acceleration_peak = " << src.acceleration_peak
                   << ", maximum_acceleration = " << src.maximum_acceleration << "}";
    }
};

adapter_vector_t const adapter_vectors[] = {
    {"standard", 0.0, 1.0, 5.0, 0.2},
    {"shifted_up", 2.0, 4.0, 5.0, 0.2},
    {"sharp", 0.5, 1.5, 2.0, 1.0},
    {"gradual", 0.0, 1.0, 10.0, 0.05},
};

struct model_curves_log_normal_adapter_test_t : TestWithParam<adapter_vector_t>
{
    real_t baseline = GetParam().baseline;
    real_t limit = GetParam().limit;
    real_t expected_peak = GetParam().acceleration_peak;
    real_t expected_max_accel = GetParam().maximum_acceleration;

    log_normal_config_t config{
        .baseline{"baseline", baseline},
        .limit{"limit", limit},
        .accel_peak{"peak", expected_peak},
        .max_accel{"max_accel", expected_max_accel},
    };

    // sigma comes out of a transcendental solve, so slope precision is solver-bound
    static constexpr auto slope_tolerance = 1e-5;

    // saturation is independent of (mu, sigma), so the endpoints hold to full precision regardless of the solver
    static constexpr auto value_tolerance = 1e-12;

    sut_t const sut = sut_t::construct(to_params<real_t>(config).value()).value();
};

TEST_P(model_curves_log_normal_adapter_test_t, adapter_yields_correct_inflection_slope)
{
    auto const y = sut(jet_t{expected_peak, df});

    EXPECT_LT(rel_error(y.df, df * expected_max_accel), slope_tolerance);
}

TEST_P(model_curves_log_normal_adapter_test_t, slope_peaks_at_configured_peak)
{
    auto const at_peak = sut(jet_t{expected_peak, df}).df;
    auto const below = sut(jet_t{0.9 * expected_peak, df}).df;
    auto const above = sut(jet_t{1.1 * expected_peak, df}).df;

    EXPECT_LT(below, at_peak);
    EXPECT_LT(above, at_peak);
}

TEST_P(model_curves_log_normal_adapter_test_t, baseline_passes_through_to_origin)
{
    EXPECT_EQ(baseline, sut(0.0));
}

TEST_P(model_curves_log_normal_adapter_test_t, has_no_interior_critical_points)
{
    EXPECT_TRUE(sut.critical_points().empty());
}

TEST_P(model_curves_log_normal_adapter_test_t, limit_passes_through_to_asymptote)
{
    // z = (log(1e6) - sigma^2)/(sigma*sqrt2) >= 14 for every row: saturated far below value_tolerance
    EXPECT_NEAR(limit, sut(expected_peak * 1e6), value_tolerance);
}

INSTANTIATE_TEST_SUITE_P(adapter, model_curves_log_normal_adapter_test_t, ValuesIn(adapter_vectors),
    test_name_generator_t<adapter_vector_t>{});

struct log_normal_conversion_failure_t
{
    char const* name;
    real_t baseline;
    real_t limit;
    real_t acceleration_peak;
    real_t maximum_acceleration;
    log_normal_conversion_error_t error;
};

struct model_curves_log_normal_conversion_failure_test_t : TestWithParam<log_normal_conversion_failure_t>
{};

TEST_P(model_curves_log_normal_conversion_failure_test_t, reports_reason)
{
    auto const& test_case = GetParam();
    auto config = log_normal_config_t{};
    config.baseline.value(test_case.baseline);
    config.limit.value(test_case.limit);
    config.accel_peak.value(test_case.acceleration_peak);
    config.max_accel.value(test_case.maximum_acceleration);

    auto const result = to_params<real_t>(config);

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), test_case.error);
}

auto log_normal_conversion_failures() -> std::vector<log_normal_conversion_failure_t>
{
    auto const parameter = [](char const* name) { return authored_parameter_error_t{name}; };
    return {
        {"limit_equals_baseline", 1.0, 1.0, 5.0, 0.2, log_normal_error_t::limit_not_above_baseline},
        {"accel_peak_zero", 1.0, 1.5, 0.0, 0.2, parameter("accel_peak")},
        {"max_accel_zero", 1.0, 1.5, 5.0, 0.0, parameter("max_accel")},
    };
}
INSTANTIATE_TEST_SUITE_P(configs, model_curves_log_normal_conversion_failure_test_t,
    ValuesIn(log_normal_conversion_failures()), test_name_generator_t<log_normal_conversion_failure_t>{});

} // namespace
} // namespace crv::model::curves
