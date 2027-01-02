// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_view.hpp"
#include <crv/i18n.hpp>
#include <crv/model/construction/common_input_builder.hpp>
#include <crv/model/construction/curve_admitter.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/test/test.hpp>
#include <crv/ui/qt/status_message_markup.hpp>
#include <cerrno>
#include <format>
#include <limits>
#include <optional>
#include <system_error>
#include <variant>

namespace crv::qt {
namespace {

using namespace testing;

struct session_status_markup_test_t : Test
{
    using report_t = session_status_t::quality_report_t;
    using x_t = report_t::spline_report_t::x_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    // applies a curve that is less accurate than requested
    static auto apply_limited_curve(session_status_t& status) -> void
    {
        auto report = report_t{.spline = {.requested_tolerance = 0.25}};
        report.spline.record(spline::interval_outcome_t::segment_budget_exhausted,
            {.left = x_t{2}, .right = x_t{4}, .metric_error = 0.5, .effective_tolerance = 0.375});
        status.show_applied(report);
    }

    session_status_t status;
};

TEST_F(session_status_markup_test_t, empty_status_has_no_markup)
{
    EXPECT_EQ(session_status_markup(status), "");
}

TEST_F(session_status_markup_test_t, shows_error)
{
    status.show_error("failure");

    EXPECT_EQ(session_status_markup(status),
        status_message_markup({.text = "failure", .severity = status_severity_t::error}));
}

TEST_F(session_status_markup_test_t, shows_diagnostic)
{
    apply_limited_curve(status);

    EXPECT_EQ(session_status_markup(status), status_message_markup(*status.diagnostic()));
}

TEST_F(session_status_markup_test_t, shows_save_failure_before_diagnostic)
{
    apply_limited_curve(status);
    status.show_save_failure("disk full");

    EXPECT_EQ(session_status_markup(status),
        status_message_markup(*status.save_failure()) + status_message_markup(*status.diagnostic()));
}

TEST_F(session_status_markup_test_t, shows_message_before_save_failure)
{
    status.show_save_failure("disk full");
    status.show_error("failure");

    EXPECT_EQ(session_status_markup(status),
        status_message_markup(status.message()) + status_message_markup(*status.save_failure()));
}

struct bypass_message_case_t
{
    pipeline::control::error_t error;
    char const* message;
};

bypass_message_case_t const bypass_message_cases[] = {
    {{.code = pipeline::control::error_code_t::bypass_unsupported, .native_error = ENOTTY},
        "The Curves driver does not support independent bypass. Update the driver."},
    {{.code = pipeline::control::error_code_t::bypass_failed, .native_error = EIO},
        "Could not disable acceleration for the selected device."},
};

struct session_view_bypass_message_test_t : TestWithParam<bypass_message_case_t>
{
    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_bypass_message_test_t, reports_specific_failure_and_native_error)
{
    auto const& test_case = GetParam();
    auto const native_error = test_case.error.native_error;
    auto const native_message = std::error_code{static_cast<int>(native_error), std::generic_category()}.message();
    auto const expected
        = QString::fromStdString(std::format("{}\nerrno {}: {}", test_case.message, native_error, native_message));

    EXPECT_EQ(session_view_t::control_error_message(test_case.error), expected);
}

INSTANTIATE_TEST_SUITE_P(errors, session_view_bypass_message_test_t, ValuesIn(bypass_message_cases));

struct admission_message_case_t
{
    model::construction::curve_admission_error_t error;
    char const* message;
};

using admission_error_t = model::construction::curve_admission_error_t;
admission_message_case_t const admission_message_cases[] = {
    {admission_error_t::curve_id, "The selected curve is invalid."},
    {admission_error_t::curve_interpretation, "The selected curve interpretation is invalid."},
    {admission_error_t::offset_continuity, "The selected offset continuity is invalid."},
    {admission_error_t::unsupported_shaping, "The selected shaping configuration is not supported."},
    {admission_error_t::positioning_mode, "The selected output positioning mode is invalid."},
    {admission_error_t::fixed_anchor_negative, "A fixed output anchor cannot be negative."},
};

struct session_view_admission_message_test_t : TestWithParam<admission_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_admission_message_test_t, reports_reason)
{
    auto const error = compiler_error_t{gain_error_t{.detail = GetParam().error}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(errors, session_view_admission_message_test_t, ValuesIn(admission_message_cases));

struct session_view_input_shaping_message_test_t : Test
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_F(session_view_input_shaping_message_test_t, reports_nonfinite_input_scale)
{
    auto const error
        = compiler_error_t{gain_error_t{.detail = model::construction::common_input_error_t::input_scale_not_finite}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8("Input scale is not finite."));
}

struct critical_point_message_case_t
{
    shaping::critical_point_error_reason_t reason;
    shaping::critical_point_origin_t origin;
    char const* message;
};

using critical_point_reason_t = shaping::critical_point_error_reason_t;
using critical_point_origin_t = shaping::critical_point_origin_t;
critical_point_message_case_t const critical_point_message_cases[] = {
    {critical_point_reason_t::nan, critical_point_origin_t::curve, "Critical point at index 3 is NaN."},
    {critical_point_reason_t::positive_infinity, critical_point_origin_t::curve,
        "Critical point at index 3 is positive infinity."},
    {critical_point_reason_t::negative_infinity, critical_point_origin_t::curve,
        "Critical point at index 3 is negative infinity."},
    {critical_point_reason_t::nan, critical_point_origin_t::nested, "Nested critical point at index 3 is NaN."},
    {critical_point_reason_t::nan, critical_point_origin_t::structural, "Shaping critical point at index 3 is NaN."},
    {critical_point_reason_t::nan, critical_point_origin_t::transformed,
        "Transformed critical point at index 3 is NaN."},
};

struct session_view_critical_point_message_test_t : TestWithParam<critical_point_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using critical_point_error_t = shaping::critical_point_error_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_critical_point_message_test_t, reports_origin_reason_and_original_index)
{
    auto const& test_case = GetParam();
    auto const error
        = compiler_error_t{gain_error_t{.detail = critical_point_error_t{test_case.reason, test_case.origin, 3}}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(test_case.message));
}

INSTANTIATE_TEST_SUITE_P(errors, session_view_critical_point_message_test_t, ValuesIn(critical_point_message_cases));

struct seed_message_case_t
{
    spline::spline_construction_error_reason_t reason;
    char const* message;
};

seed_message_case_t const seed_message_cases[] = {
    {spline::spline_construction_error_reason_t::invalid_seed_partition,
        "Could not build the acceleration curve: a critical point is out of order or out of range."},
    {spline::spline_construction_error_reason_t::segment_budget_exhausted,
        "Could not build the acceleration curve: segment budget exhausted."},
    {spline::spline_construction_error_reason_t::final_gain_decreasing,
        "Could not build the acceleration curve: gain is falling at the end of the domain."},
};

struct session_view_seed_message_test_t : TestWithParam<seed_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using spline_error_t = spline::spline_construction_error_t<gain_error_t::x_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_seed_message_test_t, reports_reason)
{
    auto const error = compiler_error_t{
        gain_error_t{.detail = spline_error_t{.reason = GetParam().reason, .left = {}, .right = {}}}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_seed_message_test_t, ValuesIn(seed_message_cases));

struct partition_message_case_t
{
    quadrature::partition_error_reason_t reason;
    char const* message;
};

partition_message_case_t const partition_message_cases[] = {
    {quadrature::partition_error_reason_t::domain_end_not_finite,
        "Could not integrate the sensitivity curve: domain end 2.5 is invalid."},
    {quadrature::partition_error_reason_t::domain_end_not_positive,
        "Could not integrate the sensitivity curve: domain end 2.5 is invalid."},
    {quadrature::partition_error_reason_t::critical_point_not_finite,
        "Could not integrate the sensitivity curve: critical point at index 3 is not finite."},
    {quadrature::partition_error_reason_t::critical_point_outside_domain,
        "Could not integrate the sensitivity curve: critical point 2.5 at index 3 is outside the domain."},
    {quadrature::partition_error_reason_t::critical_points_not_increasing,
        "Could not integrate the sensitivity curve: critical point 2.5 at index 3 is out of order."},
};

struct session_view_partition_message_test_t : TestWithParam<partition_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using partition_error_t = quadrature::partition_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_partition_message_test_t, reports_reason_and_context)
{
    auto const error = compiler_error_t{
        gain_error_t{.detail = partition_error_t{.reason = GetParam().reason, .index = 3, .coordinate = 2.5}}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_partition_message_test_t, ValuesIn(partition_message_cases));

struct rule_message_case_t
{
    quadrature::rule_error_reason_t reason;
    char const* message;
};

rule_message_case_t const rule_message_cases[] = {
    {quadrature::rule_error_reason_t::bound_not_finite,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] has a bound that is not finite."},
    {quadrature::rule_error_reason_t::width_not_finite,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] is too wide."},
    {quadrature::rule_error_reason_t::half_width_underflow,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] is too narrow."},
    {quadrature::rule_error_reason_t::result_not_finite,
        "Could not integrate the sensitivity curve: the result over [1.5, 2.5] is not finite."},
    {quadrature::rule_error_reason_t::error_not_finite,
        "Could not integrate the sensitivity curve: the error estimate over [1.5, 2.5] is not finite."},
};

struct session_view_rule_message_test_t : TestWithParam<rule_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using rule_error_t = quadrature::rule_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_rule_message_test_t, reports_reason_and_bounds)
{
    auto const error = compiler_error_t{gain_error_t{.detail = rule_error_t{
                                                         .reason = GetParam().reason,
                                                         .operation = quadrature::rule_operation_t::integrate,
                                                         .left = 1.5,
                                                         .right = 2.5,
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_rule_message_test_t, ValuesIn(rule_message_cases));

struct adaptive_message_case_t
{
    quadrature::adaptive_error_reason_t reason;
    char const* message;
};

adaptive_message_case_t const adaptive_message_cases[] = {
    {quadrature::adaptive_error_reason_t::coarse_area_not_finite,
        "Could not integrate the sensitivity curve: the result over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::child_area_not_finite,
        "Could not integrate the sensitivity curve: the result over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::child_error_not_finite,
        "Could not integrate the sensitivity curve: the error estimate over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::child_error_negative,
        "Could not integrate the sensitivity curve: the error estimate over [1.5, 2.5] is negative."},
    {quadrature::adaptive_error_reason_t::area_sum_not_finite,
        "Could not refine the sensitivity curve: the combined result over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::error_sum_not_finite,
        "Could not refine the sensitivity curve: the combined error estimate over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::area_difference_not_finite,
        "Could not refine the sensitivity curve: the change in result over [1.5, 2.5] is not finite."},
    {quadrature::adaptive_error_reason_t::no_interior_midpoint,
        "Could not refine the sensitivity curve: interval [1.5, 2.5] is too narrow to check."},
    {quadrature::adaptive_error_reason_t::unresolved_parent_geometry,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] is too narrow to sample reliably."},
};

struct session_view_adaptive_message_test_t : TestWithParam<adaptive_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using adaptive_error_t = quadrature::adaptive_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_adaptive_message_test_t, reports_reason_and_bounds)
{
    auto const error = compiler_error_t{
        gain_error_t{.detail = adaptive_error_t{.reason = GetParam().reason, .left = 1.5, .right = 2.5}}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_adaptive_message_test_t, ValuesIn(adaptive_message_cases));

struct cache_message_case_t
{
    quadrature::antiderivative_cache_error_reason_t reason;
    char const* message;
};

cache_message_case_t const cache_message_cases[] = {
    {quadrature::antiderivative_cache_error_reason_t::boundary_not_finite,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] has a bound that is not finite."},
    {quadrature::antiderivative_cache_error_reason_t::boundary_not_increasing,
        "Could not integrate the sensitivity curve: interval [1.5, 2.5] is out of order."},
    {quadrature::antiderivative_cache_error_reason_t::area_not_finite,
        "Could not integrate the sensitivity curve: the result over [1.5, 2.5] is not finite."},
    {quadrature::antiderivative_cache_error_reason_t::error_not_finite,
        "Could not integrate the sensitivity curve: the error estimate over [1.5, 2.5] is not finite."},
    {quadrature::antiderivative_cache_error_reason_t::error_negative,
        "Could not integrate the sensitivity curve: the error estimate over [1.5, 2.5] is negative."},
    {quadrature::antiderivative_cache_error_reason_t::area_total_not_finite,
        "Could not integrate the sensitivity curve: the total through input 2.5 is not finite."},
    {quadrature::antiderivative_cache_error_reason_t::error_total_not_finite,
        "Could not integrate the sensitivity curve: the total error estimate through input 2.5 is not finite."},
};

struct session_view_cache_message_test_t : TestWithParam<cache_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using antiderivative_cache_error_t = quadrature::antiderivative_cache_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_cache_message_test_t, reports_reason_and_segment)
{
    auto const error = compiler_error_t{gain_error_t{.detail = antiderivative_cache_error_t{
                                                         .reason = GetParam().reason,
                                                         .left = 1.5,
                                                         .right = 2.5,
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_cache_message_test_t, ValuesIn(cache_message_cases));

struct antiderivative_message_case_t
{
    quadrature::antiderivative_error_reason_t reason;
    char const* message;
};

antiderivative_message_case_t const antiderivative_message_cases[] = {
    {quadrature::antiderivative_error_reason_t::coordinate_not_finite,
        "Could not evaluate the integrated curve: input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::coordinate_outside_domain,
        "Could not evaluate the integrated curve: input 2.5 is outside its domain."},
    {quadrature::antiderivative_error_reason_t::input_tangent_not_finite,
        "Could not evaluate the integrated curve: the input tangent at input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::integral_not_finite,
        "Could not evaluate the integrated curve: the total at input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::integrand_not_finite,
        "Could not evaluate the integrated curve: the sensitivity at input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::tangent_not_finite,
        "Could not evaluate the integrated curve: the derivative at input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::prefix_mean_not_finite,
        "Could not evaluate the integrated curve: the mean at input 2.5 is not finite."},
    {quadrature::antiderivative_error_reason_t::mean_not_finite,
        "Could not evaluate the integrated curve: the mean at input 2.5 is not finite."},
};

struct session_view_antiderivative_message_test_t : TestWithParam<antiderivative_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using antiderivative_error_t = quadrature::antiderivative_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_antiderivative_message_test_t, reports_reason_and_coordinate)
{
    auto const error = compiler_error_t{gain_error_t{.detail = antiderivative_error_t{
                                                         .reason = GetParam().reason,
                                                         .operation = quadrature::antiderivative_operation_t::mean,
                                                         .coordinate = 2.5,
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(reasons, session_view_antiderivative_message_test_t, ValuesIn(antiderivative_message_cases));

struct target_message_case_t
{
    target::curve_target_operation_t operation;
    target::curve_target_error_reason_t reason;
    char const* message;
};

target_message_case_t const target_message_cases[] = {
    {target::curve_target_operation_t::gain, target::curve_target_error_reason_t::primal_not_finite,
        "Could not build the acceleration curve: the gain at input 2.5 is not finite."},
    {target::curve_target_operation_t::gain_jet, target::curve_target_error_reason_t::input_tangent_not_finite,
        "Could not build the acceleration curve: the gain input tangent at input 2.5 is not finite."},
    {target::curve_target_operation_t::gain_jet, target::curve_target_error_reason_t::primal_not_finite,
        "Could not build the acceleration curve: the gain at input 2.5 is not finite."},
    {target::curve_target_operation_t::gain_jet, target::curve_target_error_reason_t::tangent_not_finite,
        "Could not build the acceleration curve: the gain derivative at input 2.5 is not finite."},
    {target::curve_target_operation_t::transfer, target::curve_target_error_reason_t::primal_not_finite,
        "Could not build the acceleration curve: the transfer at input 2.5 is not finite."},
    {target::curve_target_operation_t::transfer_jet, target::curve_target_error_reason_t::input_tangent_not_finite,
        "Could not build the acceleration curve: the transfer input tangent at input 2.5 is not finite."},
    {target::curve_target_operation_t::transfer_jet, target::curve_target_error_reason_t::primal_not_finite,
        "Could not build the acceleration curve: the transfer at input 2.5 is not finite."},
    {target::curve_target_operation_t::transfer_jet, target::curve_target_error_reason_t::tangent_not_finite,
        "Could not build the acceleration curve: the transfer derivative at input 2.5 is not finite."},
    {target::curve_target_operation_t::gain, target::curve_target_error_reason_t::coordinate_before_first_query,
        "Could not build the acceleration curve: the gain at input 2.5 is before the first valid input."},
    {target::curve_target_operation_t::transfer_jet, target::curve_target_error_reason_t::coordinate_before_first_query,
        "Could not build the acceleration curve: the transfer at input 2.5 is before the first valid input."},
};

struct session_view_target_message_test_t : TestWithParam<target_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using curve_target_error_t = target::curve_target_error_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_target_message_test_t, reports_quantity_reason_and_coordinate)
{
    auto const error = compiler_error_t{gain_error_t{.detail = curve_target_error_t{
                                                         .reason = GetParam().reason,
                                                         .operation = GetParam().operation,
                                                         .coordinate = 2.5,
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(quantities, session_view_target_message_test_t, ValuesIn(target_message_cases));

struct polynomial_message_case_t
{
    spline::segment_polynomial_error_reason_t reason;
    std::optional<int_t> degree;
    char const* message;
};

// the endpoints are adjacent fixed values that round to the same scalar, so only the raw values tell them apart
polynomial_message_case_t const polynomial_message_cases[] = {
    {spline::segment_polynomial_error_reason_t::left_tangent_not_finite, std::nullopt,
        "Could not build the acceleration curve: the scaled transfer slope at the start of the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite."},
    {spline::segment_polynomial_error_reason_t::right_tangent_not_finite, std::nullopt,
        "Could not build the acceleration curve: the scaled transfer slope at the end of the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite."},
    {spline::segment_polynomial_error_reason_t::normalized_coefficient_not_finite, 2,
        "Could not build the acceleration curve: the degree 2 normalized coefficient on the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite."},
    {spline::segment_polynomial_error_reason_t::local_coefficient_not_finite, 3,
        "Could not build the acceleration curve: the degree 3 local coefficient on the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite."},
};

struct session_view_polynomial_message_test_t : TestWithParam<polynomial_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using polynomial_error_t = spline::segment_polynomial_error_t<gain_error_t::scalar_t, gain_error_t::x_t>;
    using x_t = polynomial_error_t::x_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_polynomial_message_test_t, reports_stage_degree_and_interval)
{
    auto const error = compiler_error_t{gain_error_t{.detail = polynomial_error_t{
                                                         .reason = GetParam().reason,
                                                         .degree = GetParam().degree,
                                                         .left = x_t{2},
                                                         .right = x_t{2} + x_t::literal(1),
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(stages, session_view_polynomial_message_test_t, ValuesIn(polynomial_message_cases));

struct residual_message_case_t
{
    spline::residual_error_reason_t reason;
    bool sampled;
    float_t value;
    char const* message;
};

// the coordinates are adjacent fixed values that round to the same scalar, so only the raw values tell them apart
residual_message_case_t const residual_message_cases[] = {
    {spline::residual_error_reason_t::standard_node_invalid, false, 1.5,
        "Could not measure the acceleration curve's error: the relative sample position 1.5 on the interval from 2 "
        "to 2 (raw 9007199254740992 to 9007199254740993) is not strictly between 0 and 1."},
    {spline::residual_error_reason_t::approximation_not_finite, true, std::numeric_limits<float_t>::infinity(),
        "Could not measure the acceleration curve's error: the approximated gain at input 2 (raw 9007199254740993) on "
        "the interval from 2 to 2 (raw 9007199254740992 to 9007199254740993) is not finite."},
    {spline::residual_error_reason_t::metric_error_invalid, true, -0.5,
        "Could not measure the acceleration curve's error: the gain error -0.5 at input 2 (raw 9007199254740993) on "
        "the interval from 2 to 2 (raw 9007199254740992 to 9007199254740993) is not finite and nonnegative."},
    {spline::residual_error_reason_t::weight_invalid, true, -0.5,
        "Could not measure the acceleration curve's error: the error weight -0.5 at input 2 (raw 9007199254740993) "
        "on the interval from 2 to 2 (raw 9007199254740992 to 9007199254740993) is not finite and nonnegative."},
    {spline::residual_error_reason_t::weighted_error_not_finite, true, std::numeric_limits<float_t>::infinity(),
        "Could not measure the acceleration curve's error: the weighted gain error on the interval from 2 to 2 (raw "
        "9007199254740992 to 9007199254740993) is not finite."},
    {spline::residual_error_reason_t::published_metric_error_invalid, false, -0.5,
        "Could not measure the acceleration curve's error: the measured gain error -0.5 on the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite and nonnegative."},
    {spline::residual_error_reason_t::published_weighted_error_invalid, false, -0.5,
        "Could not measure the acceleration curve's error: the measured weighted gain error -0.5 on the interval from "
        "2 to 2 (raw 9007199254740992 to 9007199254740993) is not finite and nonnegative."},
    {spline::residual_error_reason_t::published_scale_invalid, false, -0.5,
        "Could not measure the acceleration curve's error: the measured gain scale -0.5 on the interval from 2 to 2 "
        "(raw 9007199254740992 to 9007199254740993) is not finite and nonnegative."},
};

struct session_view_residual_message_test_t : TestWithParam<residual_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using residual_error_t = spline::residual_error_t<gain_error_t::scalar_t, gain_error_t::x_t>;
    using x_t = residual_error_t::x_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_residual_message_test_t, reports_quantity_value_sample_and_interval)
{
    auto const left = x_t{2};
    auto const right = left + x_t::literal(1);
    auto const error
        = compiler_error_t{gain_error_t{.detail = residual_error_t{
                                            .reason = GetParam().reason,
                                            .left = left,
                                            .right = right,
                                            .sample = GetParam().sampled ? std::optional{right} : std::nullopt,
                                            .value = GetParam().value,
                                        }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(GetParam().message));
}

INSTANTIATE_TEST_SUITE_P(quantities, session_view_residual_message_test_t, ValuesIn(residual_message_cases));

using evaluation_error_t = shaping::curve_evaluation_error_t;
using evaluation_operation_t = shaping::curve_evaluation_operation_t;

struct evaluation_message_case_t
{
    evaluation_error_t reason;
    evaluation_operation_t operation;
    char const* message;
};

evaluation_message_case_t const evaluation_operation_message_cases[] = {
    {evaluation_error_t::nan, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Not a number."},
    {evaluation_error_t::nan, evaluation_operation_t::limiter, "Curve limiting failed at input 2.5: Not a number."},
    {evaluation_error_t::nan, evaluation_operation_t::output_validation,
        "The shaped curve is invalid at input 2.5: Not a number."},
};

evaluation_message_case_t const evaluation_reason_message_cases[] = {
    {evaluation_error_t::negative_finite_result, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Negative result."},
    {evaluation_error_t::negative_infinity, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Negative infinity."},
    {evaluation_error_t::unexpected_positive_infinity, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Unexpected positive infinity."},
    {evaluation_error_t::positive_infinite_primal, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Positive infinite primal value."},
    {evaluation_error_t::nonfinite_derivative, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Nonfinite derivative."},
    {evaluation_error_t::nonfinite_input_tangent, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: Nonfinite input tangent."},
    {evaluation_error_t::input_outside_domain, evaluation_operation_t::evaluation,
        "Curve evaluation failed at input 2.5: The input is outside the curve's domain."},
};

struct session_view_evaluation_message_test_t : TestWithParam<evaluation_message_case_t>
{
    using compiler_error_t = pipeline::configuration::compiler_t::error_t;
    using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
    using evaluation_diagnostic_t = shaping::curve_evaluation_diagnostic_t<float_t>;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};
};

TEST_P(session_view_evaluation_message_test_t, reports_operation_coordinate_and_reason)
{
    auto const& test_case = GetParam();
    auto const error = compiler_error_t{gain_error_t{.detail = evaluation_diagnostic_t{
                                                         .reason = test_case.reason,
                                                         .operation = test_case.operation,
                                                         .coordinate = 2.5,
                                                     }}};

    EXPECT_EQ(compiler_error_message(error), QString::fromUtf8(test_case.message));
}

INSTANTIATE_TEST_SUITE_P(
    operations, session_view_evaluation_message_test_t, ValuesIn(evaluation_operation_message_cases));
INSTANTIATE_TEST_SUITE_P(reasons, session_view_evaluation_message_test_t, ValuesIn(evaluation_reason_message_cases));

} // namespace
} // namespace crv::qt
