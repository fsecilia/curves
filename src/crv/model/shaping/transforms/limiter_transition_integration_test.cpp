// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/model/curves/power_law.hpp>
#include <crv/model/shaping/limited_curve.hpp>
#include <crv/model/shaping/transforms/limiter.hpp>
#include <crv/model/shaping/transitions/factory.hpp>
#include <crv/model/shaping/transitions/smoothstep.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>

namespace crv::shaping::transforms {
namespace {

struct shaping_limiter_transition_integration_test_t : Test, WithParamInterface<transitions::continuity_t>
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    static constexpr auto bound = scalar_t{2};
    static constexpr auto delta_y = scalar_t{0.5};
    static constexpr auto tolerance = scalar_t{2e-12};

    transitions::transition_factory_t factory{};
};

TEST_P(shaping_limiter_transition_integration_test_t, upper_preserves_linear_delta_y_semantics)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(bound);
    });
    EXPECT_NEAR(actual, bound - delta_y, tolerance);
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_preserves_linear_delta_y_semantics)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(bound);
    });
    EXPECT_NEAR(actual, bound + delta_y, tolerance);
}

TEST_P(shaping_limiter_transition_integration_test_t, upper_transition_never_exceeds_bound)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(bound);
    });
    EXPECT_LE(actual, bound);
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_transition_never_drops_below_bound)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(bound);
    });
    EXPECT_GE(actual, bound);
}

TEST_P(shaping_limiter_transition_integration_test_t, upper_transition_derivative_is_nondecreasing_map)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(jet_t{bound, scalar_t{1}}).df;
    });
    EXPECT_GE(actual, scalar_t{0});
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_transition_derivative_is_nondecreasing_map)
{
    auto const actual = factory(GetParam(), []<typename transition_t>(transition_t transition) -> scalar_t {
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
        return sut(jet_t{bound, scalar_t{1}}).df;
    });
    EXPECT_GE(actual, scalar_t{0});
}

INSTANTIATE_TEST_SUITE_P(shaping_limiter_real_transitions, shaping_limiter_transition_integration_test_t,
    Values(transitions::continuity_t::c1, transitions::continuity_t::c2, transitions::continuity_t::c3,
        transitions::continuity_t::cinfinity));

struct nast_probe_curve_t
{
    float_t output;
    int_t* jet_calls;

    [[nodiscard]] auto operator()(float_t) const noexcept -> float_t { return output; }

    [[nodiscard]] auto operator()(jet_t<float_t> input) const noexcept -> jet_t<float_t>
    {
        ++*jet_calls;
        return {output, tangent(input)};
    }
};

TEST_F(
    shaping_limiter_transition_integration_test_t, interior_nast_underflow_does_not_create_exact_plateau_control_flow)
{
    auto const actual = factory(transitions::continuity_t::cinfinity,
        []<typename transition_t>(transition_t transition) -> std::pair<bool, int_t> {
            auto const u = scalar_t{0.001};
            auto const half_integral = transition.antiderivative(scalar_t{0.5});
            auto const half_width = std::log1p(delta_y / bound) / (scalar_t{2} * half_integral);
            auto const lower_log = std::log(bound) - half_width;
            auto const curve_output = std::exp(lower_log + scalar_t{2} * half_width * u);
            auto jet_calls = int_t{0};
            auto const limiter = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, transition).value();
            static_cast<void>(
                limiter.apply(nast_probe_curve_t{curve_output, &jet_calls}, jet_t{scalar_t{3}, scalar_t{1}}));
            return {transition.value(u) == scalar_t{0}, jet_calls};
        });
    EXPECT_EQ(actual, (std::pair{true, int_t{1}}));
}

/// no shipped transition throws, but the concept permits it
struct limiter_transition_exception_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    static constexpr auto half_integral = scalar_t{0.09375}; // smoothstep's antiderivative at 1/2

    struct mock_transition_t
    {
        virtual ~mock_transition_t() = default;
        MOCK_METHOD(scalar_t, antiderivative, (scalar_t), (const));
    };
    StrictMock<mock_transition_t> mock_transition;

    // smoothstep, except that the mock supplies the antiderivative
    struct transition_t : transitions::smoothstep_t
    {
        mock_transition_t* mock;

        [[nodiscard]] auto antiderivative(scalar_t u) const -> scalar_t { return mock->antiderivative(u); }
        [[nodiscard]] auto antiderivative(jet_t u) const -> jet_t
        {
            return {antiderivative(primal(u)), value(primal(u)) * tangent(u)};
        }
    };

    using limiter_t = upper_limiter_t<scalar_t, transition_t>;
    using curve_t = model::curves::power_law_t<scalar_t>;
    using sut_t = limited_curve_t<limiter_t, curve_t>;

    auto construct() -> sut_t
    {
        EXPECT_CALL(mock_transition, antiderivative(0.5)).WillOnce(Return(half_integral));
        auto limiter = limiter_t::construct(2.0, 0.5, transition_t{{}, &mock_transition}).value();
        return {std::move(limiter), curve_t::construct(model::curves::power_law_params_t<scalar_t>{1.0, 1.0}).value()};
    }
    sut_t sut = construct();

    auto expect_failure_then_recovery() -> void
    {
        EXPECT_CALL(mock_transition, antiderivative(DoubleNear(0.5, 1e-14)))
            .WillOnce(Throw(failure))
            .WillOnce(Return(half_integral));
    }

    auto rethrows() const { return Throws<exception_t>(Field(&exception_t::code, failure.code)); }
};

TEST_F(limiter_transition_exception_test_t, scalar_failure_escapes_limited_curve_and_allows_recovery)
{
    expect_failure_then_recovery();
    EXPECT_THAT([&] { static_cast<void>(sut(2.0)); }, rethrows());
    EXPECT_NEAR(sut(2.0), 1.5, 1e-14);
}

TEST_F(limiter_transition_exception_test_t, jet_failure_escapes_limited_curve_and_allows_recovery)
{
    auto const input = jet_t{2.0, 5.0};
    expect_failure_then_recovery();
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, rethrows());
    auto const recovered = sut(input);
    EXPECT_NEAR(primal(recovered), 1.5, 1e-14);
    EXPECT_NEAR(tangent(recovered), 1.875, 1e-14);
}

} // namespace
} // namespace crv::shaping::transforms
