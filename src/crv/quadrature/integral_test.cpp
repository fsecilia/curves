// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "integral.hpp"
#include <crv/test/test.hpp>
#include <functional>
#include <gmock/gmock.h>

namespace crv::quadrature {
namespace {

// --------------------------------------------------------------------------------------------------------------------
// compile-time tests
// --------------------------------------------------------------------------------------------------------------------

namespace compile_time_tests {

struct integrand_t
{
    constexpr auto operator()(float_t position) const noexcept -> float_t { return position * 2.0; }
};
constexpr auto integrand = integrand_t{};

struct rule_t
{
    using scalar_t = float_t;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;

        constexpr auto operator==(estimate_t const&) const noexcept -> bool = default;
    };

    constexpr auto estimate(auto left, auto right, auto const& integrand) const noexcept -> estimate_t
    {
        return {integrate(left, right, integrand), 3.5};
    }

    constexpr auto integrate(auto left, auto right, auto const& integrand) const noexcept -> scalar_t
    {
        return integrand(left) + integrand(right);
    }

    constexpr auto average(auto left, auto right, auto const& integrand) const noexcept -> scalar_t
    {
        return (integrand(left) + integrand(right)) / 2.0;
    }
};
constexpr auto rule = rule_t{};

constexpr auto compile_time_sut = integral_t{integrand, rule};

static_assert(compile_time_sut.estimate(3.0, 5.0) == rule_t::estimate_t{16.0, 3.5});
static_assert(compile_time_sut.integrate(3.0, 5.0) == 16.0);
static_assert(compile_time_sut.average(3.0, 5.0) == 8.0);
static_assert(compile_time_sut.evaluate_integrand(3.0) == 6.0);

// direct operations do not need a geometry classification, but adaptive construction does
static_assert(!is_integral<integral_t<integrand_t, rule_t>, float_t>);

// classifies only increasing bounds, so forwarding reveals whether the arguments arrive in order
struct classifying_rule_t : rule_t
{
    constexpr auto resolves(float_t left, float_t right) const noexcept -> bool { return left < right; }
};
constexpr auto classifying_sut = integral_t{integrand, classifying_rule_t{}};

static_assert(is_integral<integral_t<integrand_t, classifying_rule_t>, float_t>);
static_assert(classifying_sut.resolves(3.0, 5.0));
static_assert(!classifying_sut.resolves(5.0, 3.0));

} // namespace compile_time_tests

// --------------------------------------------------------------------------------------------------------------------
// runtime tests
// --------------------------------------------------------------------------------------------------------------------

namespace runtime_tests {

struct quadrature_integral_test_t : Test
{
    using scalar_t = float_t;

    struct mock_integrand_t
    {
        MOCK_METHOD(scalar_t, call, (scalar_t), (const));
        virtual ~mock_integrand_t() = default;
    };
    StrictMock<mock_integrand_t> mock_integrand;

    struct integrand_t
    {
        mock_integrand_t* mock = nullptr;

        auto operator()(scalar_t position) const -> scalar_t { return mock->call(position); }
    };

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;

        constexpr auto operator==(estimate_t const&) const noexcept -> bool = default;
    };

    using callable_t = std::function<scalar_t(scalar_t)>;

    struct mock_rule_t
    {
        MOCK_METHOD(estimate_t, estimate, (scalar_t left, scalar_t right, mock_integrand_t const& integrand), (const));
        MOCK_METHOD(scalar_t, integrate, (scalar_t left, scalar_t right, mock_integrand_t const& integrand), (const));
        MOCK_METHOD(scalar_t, average, (scalar_t left, scalar_t right, mock_integrand_t const& integrand), (const));
        MOCK_METHOD(estimate_t, estimate_observed, (scalar_t, scalar_t, callable_t const&), (const));
        MOCK_METHOD(scalar_t, integrate_observed, (scalar_t, scalar_t, callable_t const&), (const));
        MOCK_METHOD(bool, resolves, (scalar_t left, scalar_t right), (const, noexcept));

        virtual ~mock_rule_t() = default;
    };
    StrictMock<mock_rule_t> mock_rule;

    struct rule_t
    {
        using scalar_t = float_t;
        using estimate_t = estimate_t;

        mock_rule_t* mock = nullptr;

        auto estimate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> estimate_t
        {
            return mock->estimate(left, right, *integrand.mock);
        }

        auto integrate(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
        {
            return mock->integrate(left, right, *integrand.mock);
        }

        auto estimate(scalar_t left, scalar_t right, auto const& integrand) const -> estimate_t
        {
            return mock->estimate_observed(left, right, integrand);
        }

        auto integrate(scalar_t left, scalar_t right, auto const& integrand) const -> scalar_t
        {
            return mock->integrate_observed(left, right, integrand);
        }

        auto average(scalar_t left, scalar_t right, integrand_t const& integrand) const -> scalar_t
        {
            return mock->average(left, right, *integrand.mock);
        }

        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
    };

    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    using sut_t = integral_t<integrand_t, rule_t>;
    sut_t sut{integrand_t{&mock_integrand}, rule_t{&mock_rule}};
};

TEST_F(quadrature_integral_test_t, estimate_delegates_to_rule)
{
    auto const left = 3.0;
    auto const right = 5.0;
    auto const expected = estimate_t{.sum = 7.0, .error = 11.0};
    EXPECT_CALL(mock_rule, estimate(left, right, Ref(mock_integrand))).WillOnce(Return(expected));

    auto const actual = sut.estimate(left, right);

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_integral_test_t, integrate_delegates_to_rule)
{
    auto const left = 3.0;
    auto const right = 5.0;
    auto const expected = 7.0;
    EXPECT_CALL(mock_rule, integrate(left, right, Ref(mock_integrand))).WillOnce(Return(expected));

    auto const actual = sut.integrate(left, right);

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_integral_test_t, average_delegates_to_rule)
{
    auto const left = 3.0;
    auto const right = 5.0;
    auto const expected = 7.0;
    EXPECT_CALL(mock_rule, average(left, right, Ref(mock_integrand))).WillOnce(Return(expected));

    auto const actual = sut.average(left, right);

    EXPECT_EQ(expected, actual);
}

struct quadrature_observed_integral_test_t : quadrature_integral_test_t
{
    struct mock_observer_t
    {
        virtual ~mock_observer_t() = default;
        MOCK_METHOD(void, call, (scalar_t, scalar_t));
    };
    StrictMock<mock_observer_t> mock_observer;

    auto observer() noexcept
    {
        return [this](scalar_t position, scalar_t value) { mock_observer.call(position, value); };
    }
};

TEST_F(quadrature_observed_integral_test_t, integrate_observes_actual_evaluations)
{
    InSequence sequence;

    EXPECT_CALL(mock_rule, integrate_observed(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, callable_t const& fn) {
        return fn(4.0) + fn(4.0);
    });
    EXPECT_CALL(mock_integrand, call(4.0)).WillOnce(Return(7.0));
    EXPECT_CALL(mock_observer, call(4.0, 7.0));
    EXPECT_CALL(mock_integrand, call(4.0)).WillOnce(Return(11.0));
    EXPECT_CALL(mock_observer, call(4.0, 11.0));

    EXPECT_EQ(sut.integrate(3.0, 5.0, observer()), 18.0);
}

TEST_F(quadrature_observed_integral_test_t, estimate_observes_actual_evaluations)
{
    InSequence sequence;

    EXPECT_CALL(mock_rule, estimate_observed(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, callable_t const& fn) {
        return estimate_t{fn(4.0), 0.5};
    });
    EXPECT_CALL(mock_integrand, call(4.0)).WillOnce(Return(7.0));
    EXPECT_CALL(mock_observer, call(4.0, 7.0));

    EXPECT_EQ(sut.estimate(3.0, 5.0, observer()), (estimate_t{7.0, 0.5}));
}

TEST_F(quadrature_observed_integral_test_t, failed_integrand_evaluation_is_not_observed)
{
    EXPECT_CALL(mock_rule, integrate_observed(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, callable_t const& fn) {
        return fn(4.0);
    });
    EXPECT_CALL(mock_integrand, call(4.0)).WillOnce(Throw(failure));

    EXPECT_THAT(
        [&] { sut.integrate(3.0, 5.0, observer()); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_observed_integral_test_t, propagates_observer_failure)
{
    EXPECT_CALL(mock_rule, estimate_observed(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, callable_t const& fn) {
        return estimate_t{fn(4.0), 0.5};
    });
    EXPECT_CALL(mock_integrand, call(4.0)).WillOnce(Return(7.0));
    EXPECT_CALL(mock_observer, call(4.0, 7.0)).WillOnce(Throw(failure));

    EXPECT_THAT(
        [&] { sut.estimate(3.0, 5.0, observer()); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct quadrature_integral_resolves_test_t : quadrature_integral_test_t, WithParamInterface<bool>
{};

// the strict integrand also proves that classification does not sample
TEST_P(quadrature_integral_resolves_test_t, resolves_delegates_to_rule)
{
    EXPECT_CALL(mock_rule, resolves(3.0, 5.0)).WillOnce(Return(GetParam()));
    EXPECT_EQ(sut.resolves(3.0, 5.0), GetParam());
}

INSTANTIATE_TEST_SUITE_P(classifications, quadrature_integral_resolves_test_t, Bool());

TEST_F(quadrature_integral_test_t, evaluate_integral_delegates_to_integrand)
{
    auto const position = 3.0;
    auto const expected = 5.0;
    EXPECT_CALL(mock_integrand, call(position)).WillOnce(Return(expected));

    auto const actual = sut.evaluate_integrand(position);

    EXPECT_EQ(expected, actual);
}

TEST_F(quadrature_integral_test_t, estimate_propagates_exception)
{
    EXPECT_CALL(mock_rule, estimate(3.0, 5.0, Ref(mock_integrand))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.estimate(3.0, 5.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_integral_test_t, integrate_propagates_exception)
{
    EXPECT_CALL(mock_rule, integrate(3.0, 5.0, Ref(mock_integrand))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.integrate(3.0, 5.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_integral_test_t, average_propagates_exception)
{
    EXPECT_CALL(mock_rule, average(3.0, 5.0, Ref(mock_integrand))).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.average(3.0, 5.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(quadrature_integral_test_t, evaluate_integrand_propagates_exception)
{
    EXPECT_CALL(mock_integrand, call(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { sut.evaluate_integrand(3.0); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

} // namespace runtime_tests

} // namespace
} // namespace crv::quadrature
