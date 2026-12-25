// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "domain_warp_curve.hpp"
#include <crv/model/curves/power_law.hpp>
#include <crv/model/domain.hpp>
#include <crv/model/shaping/curve_evaluator.hpp>
#include <crv/model/shaping/input_affine_curve.hpp>
#include <crv/model/shaping/output_scaled_curve.hpp>
#include <crv/model/shaping/transforms/domain_warp.hpp>
#include <crv/model/shaping/transforms/input_affine.hpp>
#include <crv/model/shaping/transforms/output_scale.hpp>
#include <crv/model/shaping/transitions/nast.hpp>
#include <crv/model/shaping/transitions/smoothstep.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>
#include <limits>
#include <utility>
#include <vector>

namespace crv::shaping {
namespace {

using scalar_t = float_t;
using jet_t = crv::jet_t<scalar_t>;
using input_domain_t = model::input_domain_t<scalar_t>;
using smoothstep_t = transitions::smoothstep_t;
using warp_t = transforms::domain_warp_t<scalar_t, smoothstep_t>;
using power_law_t = model::curves::power_law_t;
using power_law_evaluator_t = power_law_t::evaluator_t<scalar_t>;

[[nodiscard]] auto construct_warp(scalar_t hold_width, scalar_t transition_width) -> warp_t
{
    return std::move(warp_t::construct(hold_width, transition_width, smoothstep_t{})).value();
}

struct identity_curve_t
{
    using scalar_t = crv::float_t;

    input_domain_t domain{input_domain_t::full()};

    [[nodiscard]] constexpr auto operator()(scalar_t input) const noexcept -> scalar_t { return input; }
    [[nodiscard]] constexpr auto operator()(jet_t input) const noexcept -> jet_t { return input; }
    [[nodiscard]] constexpr auto input_domain() const noexcept -> input_domain_t { return domain; }
    [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }
};

using identity_warp_curve_t = domain_warp_curve_t<warp_t, identity_curve_t>;

[[nodiscard]] auto construct_domain_sut(input_domain_t nested_domain) -> identity_warp_curve_t
{
    return {construct_warp(2.0, 4.0), identity_curve_t{nested_domain}};
}

struct domain_warp_critical_point_integration_test_t : Test
{
    struct curve_t : identity_curve_t
    {
        std::vector<scalar_t> points;
        auto critical_points() const -> std::vector<scalar_t> { return points; }
    };
    using warped_curve_t = domain_warp_curve_t<warp_t, curve_t>;

    static constexpr auto nan_value = std::numeric_limits<scalar_t>::quiet_NaN();
    static constexpr auto max_value = std::numeric_limits<scalar_t>::max();

    // holds to 2 and releases at 6, where the output is 2 and the permanent lag is 4
    static auto construct(std::vector<scalar_t> points) -> warped_curve_t
    {
        return {construct_warp(2.0, 4.0), curve_t{{}, std::move(points)}};
    }
};

// points at or below zero are never reached alone, and the preimage of the largest scalar is not representable
TEST_F(domain_warp_critical_point_integration_test_t, keeps_order_and_omits_finite_points_without_preimage)
{
    auto const sut = construct({3.0, -1.0, 2.0, 0.0, max_value, 5.0});
    EXPECT_EQ(sut.critical_points(), (std::vector<scalar_t>{2.0, 6.0, 7.0, 6.0, 9.0}));
}

TEST_F(domain_warp_critical_point_integration_test_t, rejects_nonfinite_point_after_valid_points)
{
    auto const sut = construct({3.0, 5.0, nan_value});
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        throws_diagnostic<critical_point_error_t>(critical_point_error_t{
            .reason = critical_point_error_reason_t::nan,
            .origin = critical_point_origin_t::nested,
            .index = 2,
        }));
}

TEST_F(domain_warp_critical_point_integration_test_t, outer_wrapper_preserves_inner_diagnostic)
{
    using affine_t = transforms::input_affine_t<scalar_t>;
    auto const sut = input_affine_curve_t<affine_t, warped_curve_t>{
        affine_t::construct(2.0, 1.0).value(), construct({3.0, nan_value})};
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        throws_diagnostic<critical_point_error_t>(critical_point_error_t{
            .reason = critical_point_error_reason_t::nan,
            .origin = critical_point_origin_t::nested,
            .index = 1,
        }));
}

TEST(domain_warp_power_law_integration_test_t, exact_hold_avoids_fractional_power_law_singular_jet)
{
    auto const raw = power_law_evaluator_t{power_law_t::params_t<scalar_t>{1.0, 0.5}};
    auto const sut = domain_warp_curve_t<warp_t, power_law_evaluator_t>{construct_warp(1.0, 1.0), raw};
    EXPECT_EQ(sut(jet_t{0.5, 1.0}), (jet_t{0.0, 0.0}));
}

TEST(domain_warp_power_law_integration_test_t, transition_release_resumes_ordinary_jet_composition)
{
    auto const raw = power_law_evaluator_t{power_law_t::params_t<scalar_t>{1.0, 0.5}};
    auto const warp = construct_warp(1.0, 1.0);
    auto const sut = domain_warp_curve_t<warp_t, power_law_evaluator_t>{warp, raw};
    auto const input = jet_t{1.5, 1.0};
    EXPECT_EQ(sut(input), raw(warp.apply(input)));
}

TEST(domain_warp_power_law_integration_test_t, transition_release_has_finite_tangent_at_representative_interior_point)
{
    auto const raw = power_law_evaluator_t{power_law_t::params_t<scalar_t>{1.0, 0.5}};
    auto const sut = domain_warp_curve_t<warp_t, power_law_evaluator_t>{construct_warp(1.0, 1.0), raw};
    EXPECT_TRUE(std::isfinite(sut(jet_t{1.5, 1.0}).df));
}

using affine_transform_t = transforms::input_affine_t<scalar_t>;
using affine_power_law_t = input_affine_curve_t<affine_transform_t, power_law_evaluator_t>;
using shaped_power_law_t = domain_warp_curve_t<warp_t, affine_power_law_t>;

static_assert(is_curve<shaped_power_law_t, scalar_t>);

[[nodiscard]] auto construct_warp_affine_power_law() -> shaped_power_law_t
{
    auto const raw = power_law_evaluator_t{power_law_t::params_t<scalar_t>{1.0, 0.5}};
    auto affine = affine_power_law_t{affine_transform_t::construct(1.0, -0.25).value(), raw};
    return {construct_warp(1.0, 0.0), std::move(affine)};
}

TEST(
    domain_warp_input_affine_power_law_integration_test_t, enclosing_hold_maps_physical_input_to_affine_zero_coordinate)
{
    EXPECT_EQ(construct_warp_affine_power_law()(-100.0), 0.5);
}

TEST(domain_warp_input_affine_power_law_integration_test_t, enclosing_hold_extends_domain_when_affine_zero_is_safe)
{
    EXPECT_EQ(construct_warp_affine_power_law().input_domain().first(), std::numeric_limits<scalar_t>::lowest());
}

TEST(domain_warp_input_affine_power_law_integration_test_t, post_hold_evaluation_preserves_warp_then_affine_order)
{
    auto const raw = power_law_evaluator_t{power_law_t::params_t<scalar_t>{1.0, 0.5}};
    EXPECT_EQ(construct_warp_affine_power_law()(1.5), raw(0.75));
}

TEST(domain_warp_domain_integration_test_t, full_nested_domain_keeps_full_finite_outer_domain)
{
    EXPECT_EQ(construct_domain_sut(input_domain_t::full()).input_domain(), input_domain_t::full());
}

TEST(domain_warp_domain_integration_test_t, nested_domain_below_zero_has_empty_preimage)
{
    EXPECT_TRUE(construct_domain_sut({-2.0, -1.0}).input_domain().empty());
}

TEST(domain_warp_domain_integration_test_t, nested_zero_only_domain_ends_at_exact_hold_release_frontier)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const domain = construct_domain_sut({0.0, 0.0}).input_domain();
    auto const successor = std::nextafter(domain.last(), std::numeric_limits<scalar_t>::infinity());

    EXPECT_EQ(domain.first(), std::numeric_limits<scalar_t>::lowest());
    EXPECT_EQ(warp.apply(domain.last()), 0.0);
    EXPECT_GT(warp.apply(successor), 0.0);
}

TEST(domain_warp_domain_integration_test_t, nested_first_zero_keeps_full_negative_hold_extent)
{
    EXPECT_EQ(construct_domain_sut({0.0, 0.375}).input_domain().first(), std::numeric_limits<scalar_t>::lowest());
}

TEST(domain_warp_domain_integration_test_t, positive_nested_first_excludes_hold_at_exact_representable_boundary)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const nested = input_domain_t{std::numeric_limits<scalar_t>::denorm_min(), 2.0};
    auto const domain = construct_domain_sut(nested).input_domain();
    auto const predecessor = std::nextafter(domain.first(), -std::numeric_limits<scalar_t>::infinity());

    EXPECT_TRUE(nested.contains(warp.apply(domain.first())));
    EXPECT_FALSE(nested.contains(warp.apply(predecessor)));
}

TEST(domain_warp_domain_integration_test_t, resolves_lower_endpoint_inside_smooth_transition)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const nested = input_domain_t{0.375, 4.0};
    auto const domain = construct_domain_sut(nested).input_domain();
    auto const predecessor = std::nextafter(domain.first(), -std::numeric_limits<scalar_t>::infinity());

    EXPECT_TRUE(nested.contains(warp.apply(domain.first())));
    EXPECT_FALSE(nested.contains(warp.apply(predecessor)));
}

TEST(domain_warp_domain_integration_test_t, resolves_upper_endpoint_inside_smooth_transition)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const nested = input_domain_t{0.0, 0.375};
    auto const domain = construct_domain_sut(nested).input_domain();
    auto const successor = std::nextafter(domain.last(), std::numeric_limits<scalar_t>::infinity());

    EXPECT_TRUE(nested.contains(warp.apply(domain.last())));
    EXPECT_FALSE(nested.contains(warp.apply(successor)));
}

TEST(domain_warp_domain_integration_test_t, resolves_upper_endpoint_at_release)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const nested = input_domain_t{0.0, 2.0};
    auto const domain = construct_domain_sut(nested).input_domain();
    auto const successor = std::nextafter(domain.last(), std::numeric_limits<scalar_t>::infinity());

    EXPECT_TRUE(nested.contains(warp.apply(domain.last())));
    EXPECT_FALSE(nested.contains(warp.apply(successor)));
}

TEST(domain_warp_domain_integration_test_t, resolves_upper_endpoint_after_release)
{
    auto const warp = construct_warp(2.0, 4.0);
    auto const nested = input_domain_t{0.0, 3.0};
    auto const domain = construct_domain_sut(nested).input_domain();
    auto const successor = std::nextafter(domain.last(), std::numeric_limits<scalar_t>::infinity());

    EXPECT_TRUE(nested.contains(warp.apply(domain.last())));
    EXPECT_FALSE(nested.contains(warp.apply(successor)));
}

struct domain_warp_nast_integration_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using transition_t = transitions::nast_t;
    using transform_t = transforms::domain_warp_t<scalar_t, transition_t>;

    static auto construct_transform(scalar_t hold, scalar_t release) -> transform_t
    {
        return transform_t::construct(hold, release, transition_t{}).value();
    }

    using power_law_t = model::curves::power_law_t::evaluator_t<scalar_t>;
    using warped_power_law_t = domain_warp_curve_t<transform_t, power_law_t>;

    // unit release after a hold at 16, over a power law with unit speed 1; validation sees only physical input
    static auto construct_power_law(scalar_t power) -> curve_evaluator_t<warped_power_law_t>
    {
        using params_t = model::curves::power_law_t::params_t<scalar_t>;
        return curve_evaluator_t{warped_power_law_t{
            construct_transform(16.0, 1.0), power_law_t{params_t{.unit_speed = 1.0, .power = power}}}};
    }
};

TEST_F(domain_warp_nast_integration_test_t, composes_linearly_with_curve_that_is_linear_at_origin)
{
    auto const sut = domain_warp_curve_t<transform_t, identity_curve_t>{construct_transform(1.0, 2.0), {}};
    EXPECT_NEAR(sut(2.0), 2.0 * 0.0688874741344636, 1e-16);
}

TEST_F(domain_warp_nast_integration_test_t, small_power_is_accurate_well_before_underflow)
{
    // J(0.02) is about 2.1e-25
    auto const expected = 0.56641666920885026;
    EXPECT_NEAR(construct_power_law(0.01)(16.02), expected, 1e-15);
}

/// no shipped transition throws, but the concept permits it
struct domain_warp_transition_exception_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    struct mock_transition_t
    {
        virtual ~mock_transition_t() = default;
        MOCK_METHOD(scalar_t, antiderivative, (scalar_t), (const));
    };
    StrictMock<mock_transition_t> mock_transition;

    // smoothstep, except that the mock supplies the antiderivative inside the support
    struct transition_t : smoothstep_t
    {
        mock_transition_t* mock;

        [[nodiscard]] auto antiderivative(scalar_t u) const -> scalar_t
        {
            if (u <= scalar_t{0} || u >= scalar_t{1}) return smoothstep_t::antiderivative(u);
            return mock->antiderivative(u);
        }

        [[nodiscard]] auto antiderivative(jet_t u) const -> jet_t
        {
            return {antiderivative(primal(u)), value(primal(u)) * tangent(u)};
        }
    };

    struct curve_t : identity_curve_t
    {
        auto critical_points() const -> std::vector<scalar_t> { return {0.375}; }
    };

    using warp_t = transforms::domain_warp_t<scalar_t, transition_t>;
    using warped_curve_t = domain_warp_curve_t<warp_t, curve_t>;
    using scale_t = transforms::output_scale_t<scalar_t>;
    using sut_t = output_scaled_curve_t<scale_t, warped_curve_t>;

    // holds to 2 and releases at 6
    auto construct_warp() -> warp_t { return warp_t::construct(2.0, 4.0, transition_t{{}, &mock_transition}).value(); }

    auto construct() -> sut_t { return {scale_t::construct(2.0).value(), warped_curve_t{construct_warp(), curve_t{}}}; }

    auto rethrows() const { return Throws<exception_t>(Field(&exception_t::code, failure.code)); }
};

TEST_F(domain_warp_transition_exception_test_t, lower_domain_search_failure_escapes_wrapper_construction)
{
    auto const warp = construct_warp();
    EXPECT_CALL(mock_transition, antiderivative(_)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(warped_curve_t{warp, curve_t{identity_curve_t{{0.375, 4.0}}}}); }, rethrows());
}

TEST_F(domain_warp_transition_exception_test_t, upper_domain_search_failure_escapes_wrapper_construction)
{
    auto const warp = construct_warp();
    EXPECT_CALL(mock_transition, antiderivative(_)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(warped_curve_t{warp, curve_t{identity_curve_t{{0.0, 0.375}}}}); }, rethrows());
}

TEST_F(domain_warp_transition_exception_test_t, critical_point_search_failure_escapes_composed_collection)
{
    auto const sut = construct();
    EXPECT_CALL(mock_transition, antiderivative(_)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); }, rethrows());
}

TEST_F(domain_warp_transition_exception_test_t, scalar_failure_escapes_composition_and_allows_recovery)
{
    auto const sut = construct();
    EXPECT_CALL(mock_transition, antiderivative(0.75)).WillOnce(Throw(failure)).WillOnce(Return(0.25));
    EXPECT_THAT([&] { static_cast<void>(sut(5.0)); }, rethrows());
    EXPECT_EQ(sut(5.0), 2.0);
}

TEST_F(domain_warp_transition_exception_test_t, jet_failure_escapes_composition_and_allows_recovery)
{
    auto const sut = construct();
    auto const input = jet_t{4.0, 5.0};
    EXPECT_CALL(mock_transition, antiderivative(0.5)).WillOnce(Throw(failure)).WillOnce(Return(0.125));
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, rethrows());
    EXPECT_EQ(sut(input), (jet_t{1.0, 5.0}));
}

} // namespace
} // namespace crv::shaping
