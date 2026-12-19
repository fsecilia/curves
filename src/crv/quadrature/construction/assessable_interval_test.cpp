// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "assessable_interval.hpp"
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>

namespace crv::quadrature::construction {
namespace {

struct quadrature_assessable_interval_test_t : Test
{
    using scalar_t = float_t;
    using error_t = adaptive_error_t<scalar_t>;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;
    };

    struct mock_integral_t
    {
        virtual ~mock_integral_t() = default;
        MOCK_METHOD(estimate_t, estimate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(scalar_t, integrate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
    };
    StrictMock<mock_integral_t> mock_integral;

    struct integral_t
    {
        using estimate_t = quadrature_assessable_interval_test_t::estimate_t;
        mock_integral_t* mock;

        auto estimate(scalar_t left, scalar_t right) const -> estimate_t { return mock->estimate(left, right); }
        auto integrate(scalar_t left, scalar_t right) const -> scalar_t { return mock->integrate(left, right); }
        auto resolves(scalar_t left, scalar_t right) const noexcept -> bool { return mock->resolves(left, right); }
    };
    integral_t integral{&mock_integral};

    static auto fails_with(adaptive_error_reason_t reason, scalar_t left, scalar_t right)
    {
        return throws_diagnostic<error_t>(error_t{.reason = reason, .left = left, .right = right});
    }
};

// the strict integral also proves that the integrand is never sampled
TEST_F(quadrature_assessable_interval_test_t, returns_midpoint_of_resolved_interval)
{
    EXPECT_CALL(mock_integral, resolves(2.0, 6.0)).WillOnce(Return(true));
    EXPECT_EQ(assessable_midpoint(integral, 2.0, 6.0), 4.0);
}

TEST_F(quadrature_assessable_interval_test_t, returns_midpoint_of_reversed_interval)
{
    EXPECT_CALL(mock_integral, resolves(6.0, 2.0)).WillOnce(Return(true));
    EXPECT_EQ(assessable_midpoint(integral, 6.0, 2.0), 4.0);
}

TEST_F(quadrature_assessable_interval_test_t, rejects_unresolved_interval)
{
    EXPECT_CALL(mock_integral, resolves(2.0, 6.0)).WillOnce(Return(false));
    EXPECT_THAT([&] { assessable_midpoint(integral, 2.0, 6.0); },
        fails_with(adaptive_error_reason_t::unresolved_parent_geometry, 2.0, 6.0));
}

struct unsplittable_case_t
{
    char const* name;
    float_t left;
    float_t right;
};

struct quadrature_assessable_interval_unsplittable_test_t : quadrature_assessable_interval_test_t,
                                                            WithParamInterface<unsplittable_case_t>
{};

// the strict integral also proves that the geometry is not classified
TEST_P(quadrature_assessable_interval_unsplittable_test_t, midpoint_precedes_geometry)
{
    auto const& param = GetParam();
    EXPECT_THAT([&] { assessable_midpoint(integral, param.left, param.right); },
        fails_with(adaptive_error_reason_t::no_interior_midpoint, param.left, param.right));
}

// rounding to even picks a different bound for each neighbor of 3
unsplittable_case_t const unsplittable_cases[] = {
    {"midpoint_at_left", 3.0, 0x1.8000000000001p1},
    {"midpoint_at_right", 0x1.7ffffffffffffp1, 3.0},
    {"reversed", 0x1.8000000000001p1, 3.0},
    {"zero_width", 5.0, 5.0},
};
INSTANTIATE_TEST_SUITE_P(intervals, quadrature_assessable_interval_unsplittable_test_t, ValuesIn(unsplittable_cases),
    test_name_generator_t<unsplittable_case_t>{});

} // namespace
} // namespace crv::quadrature::construction
