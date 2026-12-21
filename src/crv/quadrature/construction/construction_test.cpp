// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/lib.hpp>
#include <crv/quadrature/construction/bisector.hpp>
#include <crv/quadrature/construction/stack_seeder.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <array>
#include <gmock/gmock.h>
#include <limits>
#include <type_traits>
#include <vector>

namespace crv::quadrature::construction {
namespace {

struct quadrature_construction_test_t : Test
{
    using scalar_t = float_t;
    using segment_t = construction::segment_t<scalar_t>;
    using refinement_t = construction::refinement_t<scalar_t>;

    struct estimate_t
    {
        scalar_t sum;
        scalar_t error;
    };

    // Deliberately supplies no observed rule operations.
    struct mock_integral_t
    {
        using estimate_t = quadrature_construction_test_t::estimate_t;
        MOCK_METHOD(bool, resolves, (scalar_t, scalar_t), (const, noexcept));
        MOCK_METHOD(scalar_t, integrate, (scalar_t, scalar_t), (const));
        MOCK_METHOD(estimate_t, estimate, (scalar_t, scalar_t), (const));
    };
    StrictMock<mock_integral_t> integral;

    static_assert(!observes_samples<mock_integral_t, scalar_t>);
    static_assert(std::is_empty_v<segment_t::samples_t>);
    static_assert(is_bisector<bisector_t, mock_integral_t, scalar_t>);

    static constexpr auto parent
        = segment_t{.left = 0.0, .right = 4.0, .coarse_integral = 7.0, .tolerance = 1.0, .depth = 0};
    static constexpr auto left
        = segment_t{.left = 0.0, .right = 2.0, .coarse_integral = 2.0, .tolerance = 0.5, .depth = 1};
    static constexpr auto right
        = segment_t{.left = 2.0, .right = 4.0, .coarse_integral = 6.0, .tolerance = 0.5, .depth = 1};

    auto expect_child_geometry() -> void
    {
        EXPECT_CALL(integral, resolves(0.0, 4.0)).WillOnce(Return(true));
        EXPECT_CALL(integral, resolves(0.0, 2.0)).WillOnce(Return(true));
        EXPECT_CALL(integral, resolves(2.0, 4.0)).WillOnce(Return(true));
    }
};

TEST_F(quadrature_construction_test_t, seeds_without_recording_samples)
{
    InSequence sequence;
    EXPECT_CALL(integral, resolves(2.0, 4.0)).WillOnce(Return(true));
    EXPECT_CALL(integral, integrate(2.0, 4.0)).WillOnce(Return(6.0));
    EXPECT_CALL(integral, resolves(0.0, 2.0)).WillOnce(Return(true));
    EXPECT_CALL(integral, integrate(0.0, 2.0)).WillOnce(Return(2.0));

    auto stack = std::vector<segment_t>{};
    stack_seeder_t<scalar_t> const sut;
    sut.seed(stack, integral, 4.0, 1.0, std::array{2.0});

    auto left_seed = left;
    auto right_seed = right;
    left_seed.depth = right_seed.depth = 0;
    EXPECT_THAT(stack, ElementsAre(right_seed, left_seed));
}

TEST_F(quadrature_construction_test_t, bisects_without_recording_samples)
{
    InSequence sequence;
    expect_child_geometry();
    EXPECT_CALL(integral, estimate(0.0, 2.0)).WillOnce(Return(estimate_t{2.0, 0.125}));
    EXPECT_CALL(integral, estimate(2.0, 4.0)).WillOnce(Return(estimate_t{6.0, 0.25}));

    auto const actual = bisector_t{}(integral, parent);
    EXPECT_EQ(actual,
        (refinement_t{
            .left = left, .right = right, .refined_integral = 8.0, .refined_error = 1.0, .children_resolved = true}));
}

TEST_F(quadrature_construction_test_t, rejects_invalid_seed_result)
{
    InSequence sequence;
    EXPECT_CALL(integral, resolves(0.0, 4.0)).WillOnce(Return(true));
    EXPECT_CALL(integral, integrate(0.0, 4.0)).WillOnce(Return(std::numeric_limits<scalar_t>::infinity()));

    auto stack = std::vector<segment_t>{};
    stack_seeder_t<scalar_t> const sut;
    EXPECT_THAT([&] { sut.seed(stack, integral, 4.0, 1.0, std::array<scalar_t, 0>{}); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(adaptive_error_t<scalar_t>{
            .reason = adaptive_error_reason_t::coarse_area_not_finite, .left = 0.0, .right = 4.0}));
    EXPECT_TRUE(stack.empty());
}

TEST_F(quadrature_construction_test_t, rejects_invalid_child_error)
{
    InSequence sequence;
    expect_child_geometry();
    EXPECT_CALL(integral, estimate(0.0, 2.0)).WillOnce(Return(estimate_t{2.0, -0.125}));

    EXPECT_THAT([&] { static_cast<void>(bisector_t{}(integral, parent)); },
        throws_diagnostic<adaptive_error_t<scalar_t>>(adaptive_error_t<scalar_t>{
            .reason = adaptive_error_reason_t::child_error_negative, .left = 0.0, .right = 2.0}));
}

} // namespace
} // namespace crv::quadrature::construction
