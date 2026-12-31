// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "packed_curve.hpp"
#include <crv/i18n.hpp>
#include <crv/model/config.hpp>
#include <crv/pipeline/configuration/retained_target_composition.hpp>
#include <crv/test/test.hpp>

namespace crv::qt {
namespace {

struct packed_curve_test_t : Test
{
    using retained_target_composition_t = pipeline::configuration::retained_target_composition_t;

    i18n::identity_provider_t provider;
    i18n::scoped_provider_t scoped_provider{provider};

    previewed_target_t::handle_t const handle
        = retained_target_composition_t::create_builder()(model::curves_t{}).value();
    curve_preview_failure_t const failure{"failure"};
};

TEST_F(packed_curve_test_t, empty_variant_unpacks_without_target)
{
    EXPECT_EQ(unpack_curve_preview({}).target(), nullptr);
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

TEST_F(packed_curve_test_t, round_trip_shares_target)
{
    auto const preview = unpack_curve_preview(pack_curve_preview({previewed_target_t{handle}}));

    EXPECT_EQ(preview.target(), handle.get());
}

TEST_F(packed_curve_test_t, round_trips_failure)
{
    auto const preview = unpack_curve_preview(pack_curve_preview({failure}));

    ASSERT_NE(preview.failure(), nullptr);
    EXPECT_EQ(*preview.failure(), failure);
}

// The target alone is most of the payload, so it is the likeliest to be sent by mistake.
TEST_F(packed_curve_test_t, bare_target_unpacks_as_failure)
{
    EXPECT_NE(unpack_curve_preview(QVariant::fromValue(handle)).failure(), nullptr);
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
