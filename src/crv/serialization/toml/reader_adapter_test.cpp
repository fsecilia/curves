// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "reader_adapter.hpp"
#include <crv/serialization/exceptions.hpp>
#include <crv/test/test.hpp>
#include <format>
#include <gmock/gmock.h>

namespace crv {
namespace serialization::tomlpp {
namespace {

struct serialization_tomlpp_reader_adapter_test_t : Test
{
    enum class enum_t
    {
        value_0,
        value_1,
    };

    using sut_t = reader_adapter_t;

    read_nodes_t read_nodes;

    static auto parse(std::string_view toml_str) -> toml::table { return toml::parse(toml_str); }
};

} // namespace
} // namespace serialization::tomlpp

namespace reflection {

template <> struct enum_t<serialization::tomlpp::serialization_tomlpp_reader_adapter_test_t::enum_t>
{
    static constexpr auto map
        = sequential_enum_name_map<serialization::tomlpp::serialization_tomlpp_reader_adapter_test_t::enum_t>(
            "value_0", "value_1");
};

} // namespace reflection

namespace serialization::tomlpp {
namespace {

TEST_F(serialization_tomlpp_reader_adapter_test_t, reads_scalar_value)
{
    auto const table = parse(R"( key = 2.5 )");
    auto sut = sut_t{table, read_nodes};

    auto value = 1.0;
    auto const actual = sut.read("key", value);

    EXPECT_TRUE(actual);

    EXPECT_DOUBLE_EQ(value, 2.5);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, ignores_missing_scalar_value_without_error)
{
    auto const table = parse(R"( key = 2.5 )");
    auto sut = sut_t{table, read_nodes};

    auto const original_value = 1.0;
    auto value = original_value;
    auto const actual = sut.read("other_key", value);

    EXPECT_FALSE(actual);

    EXPECT_DOUBLE_EQ(original_value, value);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, throws_on_scalar_type_mismatch)
{
    auto const table = parse(R"( key = "value" )");
    auto sut = sut_t{table, read_nodes};

    auto const original_value = 1.0;
    auto value = original_value;

    EXPECT_THROW(sut.read("key", value), parse_x);

    // value is unchanged
    EXPECT_DOUBLE_EQ(original_value, value);
}

struct serialization_tomlpp_reader_adapter_nonfinite_test_t : serialization_tomlpp_reader_adapter_test_t,
                                                              WithParamInterface<char const*>
{};

TEST_P(serialization_tomlpp_reader_adapter_nonfinite_test_t, throws_with_location_and_leaves_value_unchanged)
{
    auto const table = parse(std::format("key = {}", GetParam()));
    auto sut = sut_t{table, read_nodes};

    auto const original_value = 1.0;
    auto value = original_value;

    EXPECT_THAT(
        [&] { sut.read("key", value); }, ThrowsMessage<parse_x>(StrEq("1:7: value for key \"key\" is not finite")));

    // value is unchanged
    EXPECT_EQ(original_value, value);
}

INSTANTIATE_TEST_SUITE_P(literals, serialization_tomlpp_reader_adapter_nonfinite_test_t,
    Values("nan", "+nan", "-nan", "inf", "+inf", "-inf"));

TEST_F(serialization_tomlpp_reader_adapter_test_t, translates_enum_from_string)
{
    auto const table = parse(R"( enum = "value_0" )");
    auto sut = sut_t{table, read_nodes};

    auto const initial_value = enum_t::value_1;
    auto const expected_value = enum_t::value_0;

    enum_t value = initial_value;
    EXPECT_TRUE(sut.read("enum", value));

    EXPECT_EQ(value, expected_value);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, ignores_missing_enum_without_error)
{
    auto const table = parse(R"( key = "value" )");
    auto sut = sut_t{table, read_nodes};

    auto const expected_value = enum_t::value_1;

    enum_t value = expected_value;
    EXPECT_FALSE(sut.read("enum", value));

    // value is unchanged
    EXPECT_EQ(value, expected_value);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, throws_on_enum_type_mismatch)
{
    auto const table = parse(R"( enum = 5.0 )");
    auto sut = sut_t{table, read_nodes};
    auto const expected_value = enum_t::value_1;

    enum_t value = expected_value;
    EXPECT_THROW(sut.read("enum", value), parse_x);

    // value is unchanged
    EXPECT_EQ(value, expected_value);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, throws_on_invalid_enum_value)
{
    auto const table = parse(R"( enum = "value_minus_1" )");
    auto sut = sut_t{table, read_nodes};
    auto const expected_value = enum_t::value_1;

    enum_t value = expected_value;
    EXPECT_THROW(sut.read("enum", value), parse_x);

    // value is unchanged
    EXPECT_EQ(value, expected_value);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, opens_valid_section)
{
    auto const table = parse(R"(
        [section]
        key = 5.0
    )");
    auto sut = sut_t{table, read_nodes};

    // get nested section
    auto section = sut.get_section("section");
    EXPECT_TRUE(section.has_value());

    // read from nested section
    auto value = 0.0;

    auto const actual = section->read("key", value);

    EXPECT_TRUE(actual);

    EXPECT_DOUBLE_EQ(value, 5.0);
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, throws_when_section_is_scalar)
{
    auto const table = parse(R"( key = 5.0 )"); // value instead of section
    auto sut = sut_t{table, read_nodes};

    EXPECT_THROW(static_cast<void>(sut.get_section("key")), parse_x);
}

//
// records what was read
//

TEST_F(serialization_tomlpp_reader_adapter_test_t, records_scalar_value)
{
    auto const table = parse("key = 2.5");
    auto value = 0.0;
    sut_t{table, read_nodes}.read("key", value);
    EXPECT_THAT(read_nodes, UnorderedElementsAre(table.get("key")));
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, records_enum)
{
    auto const table = parse(R"(key = "value_1")");
    auto value = enum_t::value_0;
    sut_t{table, read_nodes}.read("key", value);
    EXPECT_THAT(read_nodes, UnorderedElementsAre(table.get("key")));
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, records_section_and_its_values)
{
    auto const table = parse("section.key = 2.5");
    auto value = 0.0;
    sut_t{table, read_nodes}.get_section("section")->read("key", value);
    EXPECT_THAT(
        read_nodes, UnorderedElementsAre(table.get("section"), table.get_as<toml::table>("section")->get("key")));
}

TEST_F(serialization_tomlpp_reader_adapter_test_t, does_not_record_missing_keys)
{
    auto const table = parse("key = 2.5");
    auto value = 0.0;
    sut_t{table, read_nodes}.read("other_key", value);
    EXPECT_THAT(read_nodes, IsEmpty());
}

} // namespace
} // namespace serialization::tomlpp
} // namespace crv
