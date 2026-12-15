// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/model/curves/power_law.hpp>
#include <crv/model/shaping/limited_curve.hpp>
#include <crv/model/shaping/transforms/limiter.hpp>
#include <crv/model/shaping/transitions/construction/transition_factory_builder.hpp>
#include <crv/quadrature/antiderivative_factory.hpp>
#include <crv/test/test.hpp>
#include <cmath>
#include <gmock/gmock.h>

namespace crv::shaping::transforms {
namespace {

struct shaping_limiter_transition_integration_test_t : Test, WithParamInterface<transitions::continuity_t>
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using antiderivative_factory_t = quadrature::antiderivative_factory_t<scalar_t>;
    using builder_t = transitions::construction::transition_factory_builder_t<antiderivative_factory_t>;
    using factory_t = builder_t::factory_t;

    static constexpr auto bound = scalar_t{2};
    static constexpr auto delta_y = scalar_t{0.5};
    static constexpr auto tolerance = scalar_t{2e-12};

    builder_t builder{antiderivative_factory_t{}, scalar_t{1e-12}, int_t{32}};
    factory_t factory = builder();
};

TEST_P(shaping_limiter_transition_integration_test_t, upper_preserves_linear_delta_y_semantics)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
        return sut(bound);
    });
    EXPECT_NEAR(actual, bound - delta_y, tolerance);
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_preserves_linear_delta_y_semantics)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
        return sut(bound);
    });
    EXPECT_NEAR(actual, bound + delta_y, tolerance);
}

TEST_P(shaping_limiter_transition_integration_test_t, upper_transition_never_exceeds_bound)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
        return sut(bound);
    });
    EXPECT_LE(actual, bound);
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_transition_never_drops_below_bound)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
        return sut(bound);
    });
    EXPECT_GE(actual, bound);
}

TEST_P(shaping_limiter_transition_integration_test_t, upper_transition_derivative_is_nondecreasing_map)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = upper_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
        return sut(jet_t{bound, scalar_t{1}}).df;
    });
    EXPECT_GE(actual, scalar_t{0});
}

TEST_P(shaping_limiter_transition_integration_test_t, lower_transition_derivative_is_nondecreasing_map)
{
    auto const actual = factory(GetParam(), []<typename product_t>(product_t product) -> scalar_t {
        using transition_t = typename product_t::transition_t;
        auto const sut = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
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
    auto const actual = factory(
        transitions::continuity_t::cinfinity, []<typename product_t>(product_t product) -> std::pair<bool, int_t> {
            using transition_t = typename product_t::transition_t;
            auto const u = scalar_t{0.001};
            auto const half_integral = product.transition.antiderivative(scalar_t{0.5});
            auto const half_width = std::log1p(delta_y / bound) / (scalar_t{2} * half_integral);
            auto const lower_log = std::log(bound) - half_width;
            auto const curve_output = std::exp(lower_log + scalar_t{2} * half_width * u);
            auto jet_calls = int_t{0};
            auto const limiter
                = lower_limiter_t<scalar_t, transition_t>::construct(bound, delta_y, product.transition).value();
            static_cast<void>(
                limiter.apply(nast_probe_curve_t{curve_output, &jet_calls}, jet_t{scalar_t{3}, scalar_t{1}}));
            return {product.transition.value(u) == scalar_t{0}, jet_calls};
        });
    EXPECT_EQ(actual, (std::pair{true, int_t{1}}));
}

struct limiter_nast_exception_test_t : Test
{
    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    struct mock_antiderivative_t
    {
        virtual ~mock_antiderivative_t() = default;
        MOCK_METHOD(scalar_t, evaluate, (scalar_t), (const));
    };
    StrictMock<mock_antiderivative_t> mock_antiderivative;

    struct antiderivative_t
    {
        mock_antiderivative_t* mock;
        auto domain_end() const noexcept -> scalar_t { return 0.5; }
        auto operator()(scalar_t u) const -> scalar_t { return mock->evaluate(u); }
    };

    using transition_t = transitions::nast_t<scalar_t, antiderivative_t>;
    using limiter_t = upper_limiter_t<scalar_t, transition_t>;
    using curve_t = model::curves::power_law_t::evaluator_t<scalar_t>;
    using sut_t = limited_curve_t<limiter_t, curve_t>;
    static constexpr auto half_integral = scalar_t{0.0688874741344636};

    auto construct() -> sut_t
    {
        EXPECT_CALL(mock_antiderivative, evaluate(0.5)).WillOnce(Return(half_integral));
        auto limiter = limiter_t::construct(2.0, 0.5, transition_t{antiderivative_t{&mock_antiderivative}}).value();
        return {std::move(limiter), curve_t{model::curves::power_law_t::params_t<scalar_t>{1.0, 1.0}}};
    }
};

TEST_F(limiter_nast_exception_test_t, scalar_failure_escapes_limited_curve_and_allows_recovery)
{
    auto const sut = construct();
    EXPECT_CALL(mock_antiderivative, evaluate(DoubleNear(0.5, 1e-14)))
        .WillOnce(Throw(failure))
        .WillOnce(Return(half_integral));
    EXPECT_THAT([&] { static_cast<void>(sut(2.0)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
    EXPECT_NEAR(sut(2.0), 1.5, 1e-14);
}

TEST_F(limiter_nast_exception_test_t, jet_failure_escapes_limited_curve_and_allows_recovery)
{
    auto const sut = construct();
    auto const input = jet_t{2.0, 5.0};
    EXPECT_CALL(mock_antiderivative, evaluate(DoubleNear(0.5, 1e-14)))
        .WillOnce(Throw(failure))
        .WillOnce(Return(half_integral));
    EXPECT_THAT([&] { static_cast<void>(sut(input)); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
    auto const recovered = sut(input);
    EXPECT_NEAR(primal(recovered), 1.5, 1e-14);
    EXPECT_NEAR(tangent(recovered), 1.875, 1e-14);
}

} // namespace
} // namespace crv::shaping::transforms
