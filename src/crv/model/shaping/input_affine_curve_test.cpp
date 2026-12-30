// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "input_affine_curve.hpp"
#include <crv/curves/domain.hpp>
#include <crv/math/jet/jet.hpp>
#include <crv/test/diagnostic_exception.hpp>
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace crv::shaping {
namespace {

struct shaping_input_affine_curve_test_t : Test
{
    struct exception_t
    {
        int_t code;
    };
    exception_t const failure{73};

    using scalar_t = float_t;
    using jet_t = crv::jet_t<scalar_t>;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    struct mock_transform_t
    {
        virtual ~mock_transform_t() = default;
        MOCK_METHOD(input_domain_t, preimage, (input_domain_t), (const));

        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
        MOCK_METHOD(jet_t, log, (jet_t), (const));
        MOCK_METHOD(std::optional<scalar_t>, inverse, (scalar_t), (const));
    };
    StrictMock<mock_transform_t> mock_transform;

    struct transform_t
    {
        mock_transform_t* mock;

        [[nodiscard]] auto preimage(input_domain_t domain) const -> input_domain_t { return mock->preimage(domain); }
        [[nodiscard]] auto apply(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto apply(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto apply_log(jet_t input) const -> jet_t { return mock->log(input); }
        [[nodiscard]] auto try_inverse(scalar_t input) const -> std::optional<scalar_t> { return mock->inverse(input); }
    };

    struct mock_curve_t
    {
        virtual ~mock_curve_t() = default;

        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
        MOCK_METHOD(std::vector<scalar_t>, critical_points, (), (const));
        MOCK_METHOD(input_domain_t, input_domain, (), (const));
    };
    StrictMock<mock_curve_t> mock_curve;

    struct curve_t
    {
        using scalar_t = shaping_input_affine_curve_test_t::scalar_t;

        mock_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> curves::input_domain_t<scalar_t> { return mock->input_domain(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return mock->critical_points(); }
    };

    static_assert(curves::is_curve<curve_t, scalar_t>);

    using sut_t = input_affine_curve_t<transform_t, curve_t>;
    auto create() -> sut_t
    {
        InSequence sequence;
        EXPECT_CALL(mock_curve, input_domain()).WillOnce(Return(input_domain_t::full()));
        EXPECT_CALL(mock_transform, preimage(input_domain_t::full())).WillOnce(Return(input_domain_t::full()));
        return {transform_t{&mock_transform}, curve_t{&mock_curve}};
    }
    sut_t sut = create();
};

TEST_F(shaping_input_affine_curve_test_t, composes_scalar_transform_before_curve)
{
    auto const input = scalar_t{3};
    auto const transformed = scalar_t{5};
    auto const expected = scalar_t{7};
    EXPECT_CALL(mock_transform, scalar(input)).WillOnce(Return(transformed));
    EXPECT_CALL(mock_curve, scalar(transformed)).WillOnce(Return(expected));
    EXPECT_EQ(sut(input), expected);
}

TEST_F(shaping_input_affine_curve_test_t, composes_jet_transform_before_curve)
{
    auto const input = jet_t{scalar_t{3}, scalar_t{5}};
    auto const transformed = jet_t{scalar_t{7}, scalar_t{11}};
    auto const expected = jet_t{scalar_t{13}, scalar_t{17}};
    EXPECT_CALL(mock_transform, jet(input)).WillOnce(Return(transformed));
    EXPECT_CALL(mock_curve, jet(transformed)).WillOnce(Return(expected));
    EXPECT_EQ(sut(input), expected);
}

struct shaping_input_affine_log_native_curve_test_t : shaping_input_affine_curve_test_t
{
    struct mock_log_curve_t
    {
        virtual ~mock_log_curve_t() = default;
        MOCK_METHOD(scalar_t, scalar, (scalar_t), (const));
        MOCK_METHOD(jet_t, jet, (jet_t), (const));
    };
    StrictMock<mock_log_curve_t> mock_log_curve;

    struct log_native_curve_t
    {
        using scalar_t = shaping_input_affine_curve_test_t::scalar_t;

        mock_log_curve_t* mock;

        [[nodiscard]] auto operator()(scalar_t input) const -> scalar_t { return input; }
        [[nodiscard]] auto operator()(jet_t input) const -> jet_t { return input; }
        [[nodiscard]] auto evaluate_log(scalar_t input) const -> scalar_t { return mock->scalar(input); }
        [[nodiscard]] auto evaluate_log(jet_t input) const -> jet_t { return mock->jet(input); }
        [[nodiscard]] auto input_domain() const -> input_domain_t { return input_domain_t::full(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };

    using log_sut_t = input_affine_curve_t<transform_t, log_native_curve_t>;
    auto create_log() -> log_sut_t
    {
        EXPECT_CALL(mock_transform, preimage(input_domain_t::full())).WillOnce(Return(input_domain_t::full()));
        return {transform_t{&mock_transform}, log_native_curve_t{&mock_log_curve}};
    }
    log_sut_t log_sut = create_log();

    static_assert(curves::is_log_native_curve<log_sut_t, scalar_t>);
    static_assert(!curves::is_log_native_curve<sut_t, scalar_t>);
};

TEST_F(shaping_input_affine_log_native_curve_test_t, composes_scalar_logarithm)
{
    EXPECT_CALL(mock_transform, log(jet_t{3.0})).WillOnce(Return(jet_t{5.0}));
    EXPECT_CALL(mock_log_curve, scalar(5.0)).WillOnce(Return(7.0));
    EXPECT_EQ(log_sut.evaluate_log(3.0), 7.0);
}

TEST_F(shaping_input_affine_log_native_curve_test_t, composes_jet_logarithm)
{
    EXPECT_CALL(mock_transform, log(jet_t{3.0, 5.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_log_curve, jet(jet_t{7.0, 11.0})).WillOnce(Return(jet_t{13.0, 17.0}));
    EXPECT_EQ(log_sut.evaluate_log(jet_t{3.0, 5.0}), (jet_t{13.0, 17.0}));
}

TEST_F(shaping_input_affine_curve_test_t, inverse_maps_nested_critical_points)
{
    auto const nested_points = std::vector<scalar_t>{2, 6};
    auto const expected = std::vector<scalar_t>{3, 5};
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(nested_points));
    EXPECT_CALL(mock_transform, inverse(scalar_t{2})).WillOnce(Return(scalar_t{3}));
    EXPECT_CALL(mock_transform, inverse(scalar_t{6})).WillOnce(Return(scalar_t{5}));
    EXPECT_EQ(sut.critical_points(), expected);
}

TEST_F(shaping_input_affine_curve_test_t, omits_unrepresentable_inverse_critical_point)
{
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(std::vector<scalar_t>{2}));
    EXPECT_CALL(mock_transform, inverse(scalar_t{2})).WillOnce(Return(std::nullopt));
    EXPECT_TRUE(sut.critical_points().empty());
}

TEST_F(shaping_input_affine_curve_test_t, propagates_transform_scalar_failure)
{
    EXPECT_CALL(mock_transform, scalar(scalar_t{3})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(scalar_t{3})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_curve_scalar_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_transform, scalar(scalar_t{3})).WillOnce(Return(scalar_t{5}));
    EXPECT_CALL(mock_curve, scalar(scalar_t{5})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(scalar_t{3})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_transform_jet_failure)
{
    EXPECT_CALL(mock_transform, jet(jet_t{3.0, 5.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_curve_jet_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_transform, jet(jet_t{3.0, 5.0})).WillOnce(Return(jet_t{7.0, 11.0}));
    EXPECT_CALL(mock_curve, jet(jet_t{7.0, 11.0})).WillOnce(Throw(failure));
    EXPECT_THAT(
        [&] { static_cast<void>(sut(jet_t{3.0, 5.0})); }, Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_nested_domain_construction_failure)
{
    EXPECT_CALL(mock_curve, input_domain()).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut_t(transform_t{&mock_transform}, curve_t{&mock_curve})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_preimage_construction_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, input_domain()).WillOnce(Return(input_domain_t::full()));
    EXPECT_CALL(mock_transform, preimage(input_domain_t::full())).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut_t(transform_t{&mock_transform}, curve_t{&mock_curve})); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

TEST_F(shaping_input_affine_curve_test_t, propagates_critical_point_inverse_failure)
{
    InSequence sequence;
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(std::vector<scalar_t>{3.0, 5.0}));
    EXPECT_CALL(mock_transform, inverse(3.0)).WillOnce(Throw(failure));
    EXPECT_THAT([&] { static_cast<void>(sut.critical_points()); },
        Throws<exception_t>(Field(&exception_t::code, failure.code)));
}

struct input_affine_nonfinite_point_case_t
{
    char const* name;
    float_t point;
    critical_point_error_reason_t reason;
};

input_affine_nonfinite_point_case_t const input_affine_nonfinite_point_cases[] = {
    {"nan", std::numeric_limits<float_t>::quiet_NaN(), critical_point_error_reason_t::nan},
    {"positive_infinity", std::numeric_limits<float_t>::infinity(), critical_point_error_reason_t::positive_infinity},
    {"negative_infinity", -std::numeric_limits<float_t>::infinity(), critical_point_error_reason_t::negative_infinity},
};

struct shaping_input_affine_curve_nonfinite_point_test_t : shaping_input_affine_curve_test_t,
                                                           WithParamInterface<input_affine_nonfinite_point_case_t>
{
    auto expect_error(critical_point_origin_t origin, std::size_t index) -> void
    {
        auto const expected = critical_point_error_t{.reason = GetParam().reason, .origin = origin, .index = index};
        EXPECT_THAT(
            [this] { static_cast<void>(sut.critical_points()); }, throws_diagnostic<critical_point_error_t>(expected));
    }
};

// the strict transform also proves that the valid earlier points are not mapped
TEST_P(shaping_input_affine_curve_nonfinite_point_test_t, rejects_nested_point_before_transforming)
{
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(std::vector<scalar_t>{2.0, 6.0, GetParam().point, 8.0}));
    expect_error(critical_point_origin_t::nested, 2);
}

TEST_P(shaping_input_affine_curve_nonfinite_point_test_t, rejects_transformed_point_with_nested_index)
{
    EXPECT_CALL(mock_curve, critical_points()).WillOnce(Return(std::vector<scalar_t>{2.0, 6.0}));
    EXPECT_CALL(mock_transform, inverse(2.0)).WillOnce(Return(std::nullopt));
    EXPECT_CALL(mock_transform, inverse(6.0)).WillOnce(Return(GetParam().point));
    expect_error(critical_point_origin_t::transformed, 1);
}

INSTANTIATE_TEST_SUITE_P(points, shaping_input_affine_curve_nonfinite_point_test_t,
    ValuesIn(input_affine_nonfinite_point_cases), test_name_generator_t<input_affine_nonfinite_point_case_t>{});

TEST(shaping_input_affine_domain_test_t, stores_completed_transform_preimage)
{
    using scalar_t = float_t;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    struct transform_t
    {
        int_t* preimage_calls;
        input_domain_t* nested_domain;
        input_domain_t resolved;

        [[nodiscard]] auto preimage(input_domain_t domain) const noexcept -> input_domain_t
        {
            ++*preimage_calls;
            *nested_domain = domain;
            return resolved;
        }

        [[nodiscard]] constexpr auto apply(scalar_t input) const noexcept -> scalar_t { return input; }
        [[nodiscard]] constexpr auto try_inverse(scalar_t input) const noexcept -> std::optional<scalar_t>
        {
            return input;
        }
    };

    struct curve_t
    {
        using scalar_t = crv::float_t;

        [[nodiscard]] constexpr auto operator()(scalar_t input) const noexcept -> scalar_t { return input; }
        [[nodiscard]] constexpr auto input_domain() const noexcept -> curves::input_domain_t<scalar_t>
        {
            return {2.0, 7.0};
        }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };

    auto calls = int_t{};
    auto nested_domain = input_domain_t{};
    auto const expected = input_domain_t{-3.0, 11.0};
    auto const sut = input_affine_curve_t<transform_t, curve_t>{{&calls, &nested_domain, expected}, {}};
    EXPECT_EQ(sut.input_domain(), expected);
    EXPECT_EQ(nested_domain, (input_domain_t{2.0, 7.0}));
    EXPECT_EQ(calls, 1);
}

#if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

TEST(shaping_input_affine_domain_test_t, rejects_scalar_input_outside_stored_preimage)
{
    using scalar_t = float_t;
    using input_domain_t = curves::input_domain_t<scalar_t>;

    struct transform_t
    {
        [[nodiscard]] constexpr auto preimage(input_domain_t) const noexcept -> input_domain_t { return {1.0, 2.0}; }
        [[nodiscard]] constexpr auto apply(scalar_t input) const noexcept -> scalar_t { return input; }
        [[nodiscard]] constexpr auto try_inverse(scalar_t input) const noexcept -> std::optional<scalar_t>
        {
            return input;
        }
    };

    struct curve_t
    {
        using scalar_t = crv::float_t;
        [[nodiscard]] constexpr auto operator()(scalar_t input) const noexcept -> scalar_t { return input; }
        [[nodiscard]] constexpr auto input_domain() const noexcept -> input_domain_t { return input_domain_t::full(); }
        [[nodiscard]] auto critical_points() const -> std::vector<scalar_t> { return {}; }
    };

    auto const sut = input_affine_curve_t<transform_t, curve_t>{{}, {}};
    EXPECT_DEATH(static_cast<void>(sut(0.0)), "input outside domain");
}

#endif // #if defined CRV_ENABLE_DEATH_TESTS && !defined NDEBUG

} // namespace
} // namespace crv::shaping
