// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "sampled_integral.hpp"
#include <crv/test/test.hpp>
#include <functional>
#include <gmock/gmock.h>
#include <stdexcept>

namespace crv::quadrature::construction {
namespace {

struct sampled_integral_test_t : Test
{
    using scalar_t = float_t;
    using observer_t = std::function<void(scalar_t, scalar_t)>;
    using sample_t = construction::sample_t<scalar_t>;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;

        constexpr auto operator==(estimate_t const&) const noexcept -> bool = default;
    };

    struct mock_integral_t
    {
        virtual ~mock_integral_t() = default;
        MOCK_METHOD(scalar_t, integrate, (scalar_t left, scalar_t right, observer_t const& observer), (const));
        MOCK_METHOD(estimate_t, estimate, (scalar_t left, scalar_t right, observer_t const& observer), (const));
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
        MOCK_METHOD(scalar_t, evaluate_integrand, (scalar_t), (const));
    };
    StrictMock<mock_integral_t> mock_integral;

    struct integral_t
    {
        using scalar_t = sampled_integral_test_t::scalar_t;
        using estimate_t = sampled_integral_test_t::estimate_t;

        mock_integral_t* mock = nullptr;

        auto integrate(scalar_t left, scalar_t right, auto const& observer) const -> scalar_t
        {
            return mock->integrate(left, right, observer);
        }
        auto estimate(scalar_t left, scalar_t right, auto const& observer) const -> estimate_t
        {
            return mock->estimate(left, right, observer);
        }
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
        auto evaluate_integrand(scalar_t position) const -> scalar_t { return mock->evaluate_integrand(position); }
    };
    integral_t integral{&mock_integral};
    sampled_integral_t<integral_t> sut{integral};
};

TEST_F(sampled_integral_test_t, retains_integral_and_samples)
{
    EXPECT_CALL(mock_integral, integrate(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, observer_t const& observer) {
        observer(4.0, 7.0);
        observer(3.5, 6.0);
        observer(4.0, 7.0);
        return 19.0;
    });

    auto const actual = sut.integrate(3.0, 5.0);

    EXPECT_EQ(actual.sum, 19.0);
    EXPECT_THAT(actual.samples, ElementsAre(sample_t{4.0, 7.0}, sample_t{3.5, 6.0}, sample_t{4.0, 7.0}));
}

TEST_F(sampled_integral_test_t, retains_estimate_and_samples)
{
    EXPECT_CALL(mock_integral, estimate(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, observer_t const& observer) {
        observer(4.0, 7.0);
        observer(3.5, 6.0);
        return estimate_t{13.0, 0.5};
    });

    auto const actual = sut.estimate(3.0, 5.0);

    EXPECT_EQ(actual.estimate, (estimate_t{13.0, 0.5}));
    EXPECT_THAT(actual.samples, ElementsAre(sample_t{4.0, 7.0}, sample_t{3.5, 6.0}));
}

TEST_F(sampled_integral_test_t, each_result_owns_its_samples)
{
    InSequence sequence;
    EXPECT_CALL(mock_integral, integrate(3.0, 5.0, _)).WillOnce([](scalar_t, scalar_t, observer_t const& observer) {
        observer(4.0, 7.0);
        return 7.0;
    });
    EXPECT_CALL(mock_integral, integrate(5.0, 7.0, _)).WillOnce([](scalar_t, scalar_t, observer_t const& observer) {
        observer(6.0, 9.0);
        return 9.0;
    });

    auto const first = sut.integrate(3.0, 5.0);
    auto const second = sut.integrate(5.0, 7.0);

    EXPECT_THAT(first.samples, ElementsAre(sample_t{4.0, 7.0}));
    EXPECT_THAT(second.samples, ElementsAre(sample_t{6.0, 9.0}));
}

TEST_F(sampled_integral_test_t, propagates_failure_after_partial_sampling)
{
    EXPECT_CALL(mock_integral, integrate(3.0, 5.0, _))
        .WillOnce([](scalar_t, scalar_t, observer_t const& observer) -> scalar_t {
            observer(4.0, 7.0);
            throw std::runtime_error{"sample failed"};
        });
    EXPECT_THROW(sut.integrate(3.0, 5.0), std::runtime_error);

    EXPECT_CALL(mock_integral, integrate(3.0, 3.0, _)).WillOnce(Return(0.0));
    EXPECT_THAT(sut.integrate(3.0, 3.0).samples, IsEmpty());
}

TEST_F(sampled_integral_test_t, forwards_geometry_classification)
{
    EXPECT_CALL(mock_integral, resolves(3.0, 5.0)).WillOnce(Return(false));
    EXPECT_FALSE(sut.resolves(3.0, 5.0));
}

TEST_F(sampled_integral_test_t, evaluates_independent_sample_directly)
{
    EXPECT_CALL(mock_integral, evaluate_integrand(4.0)).WillOnce(Return(7.0));
    EXPECT_EQ(sut.evaluate_integrand(4.0), 7.0);
}

} // namespace
} // namespace crv::quadrature::construction
