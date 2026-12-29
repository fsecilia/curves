// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "packed_curve.hpp"
#include <crv/i18n.hpp>
#include <crv/model/curves/curves.hpp>
#include <crv/test/test.hpp>

namespace crv::qt {
namespace {

struct packed_curve_test_t : Test
{
    using scalar_t = float_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    composed_curve_t const curve
        = model::curves::create_composed_curve<scalar_t>(model::curves::synchronous_config_t{}).value();
    curve_preview_failure_t const failure{"failure"};
};

TEST_F(packed_curve_test_t, empty_variant_unpacks_without_curve)
{
    EXPECT_EQ(unpack_curve_preview({}).curve(), nullptr);
}

TEST_F(packed_curve_test_t, empty_variant_is_not_a_failure)
{
    EXPECT_EQ(unpack_curve_preview({}).failure(), nullptr);
}

TEST_F(packed_curve_test_t, round_trips_absent_preview)
{
    auto const preview = unpack_curve_preview(pack_curve_preview({}));

    EXPECT_TRUE(std::holds_alternative<std::monostate>(preview.state));
}

TEST_F(packed_curve_test_t, round_trips_curve)
{
    auto const preview = unpack_curve_preview(pack_curve_preview({curve}));

    ASSERT_NE(preview.curve(), nullptr);
    EXPECT_EQ((*preview.curve())(scalar_t{7}), curve(scalar_t{7}));
}

TEST_F(packed_curve_test_t, round_trips_failure)
{
    auto const preview = unpack_curve_preview(pack_curve_preview({failure}));

    ASSERT_NE(preview.failure(), nullptr);
    EXPECT_EQ(*preview.failure(), failure);
}

// A bare curve is the previous payload, so it is the likeliest to be sent by mistake.
TEST_F(packed_curve_test_t, bare_curve_unpacks_as_failure)
{
    EXPECT_NE(unpack_curve_preview(QVariant::fromValue(curve)).failure(), nullptr);
}

//
// unexpected types
//

struct unexpected_type_case_t
{
    char const* name;
    QVariant variant;
    char const* message;
};

struct packed_curve_unexpected_type_test_t : packed_curve_test_t, WithParamInterface<unexpected_type_case_t>
{};

TEST_P(packed_curve_unexpected_type_test_t, unpacks_as_failure_that_names_type)
{
    auto const preview = unpack_curve_preview(GetParam().variant);

    ASSERT_NE(preview.failure(), nullptr);
    EXPECT_EQ(preview.failure()->message, GetParam().message);
}

unexpected_type_case_t const unexpected_type_cases[] = {
    {"number", QVariant{17}, "The preview received a value of unexpected type int."},
    {"text", QVariant{QString{"curve"}}, "The preview received a value of unexpected type QString."},
    {"null", QVariant::fromValue(nullptr), "The preview received a value of unexpected type std::nullptr_t."},
};
INSTANTIATE_TEST_SUITE_P(types, packed_curve_unexpected_type_test_t, ValuesIn(unexpected_type_cases),
    test_name_generator_t<unexpected_type_case_t>{});

} // namespace
} // namespace crv::qt
