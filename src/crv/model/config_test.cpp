// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "config.hpp"
#include <crv/serialization/exceptions.hpp>
#include <crv/serialization/toml/toml.hpp>
#include <crv/test/test.hpp>
#include <format>
#include <limits>
#include <sstream>
#include <string>
#include <toml++/toml.hpp>

namespace crv::model {
namespace {

TEST(model_test, round_trip)
{
    using serializer_t = serialization::tomlpp::serializer_t;
    using deserializer_t = serialization::tomlpp::deserializer_t;

    auto expected_root = root_t{};
    auto actual_root = root_t{};

    // graphs initially same
    EXPECT_EQ(expected_root, actual_root);

    // perturb expected
    expected_root.version.value(3);
    expected_root.device.name.value("name");
    expected_root.device.dpi.value(26000);
    expected_root.device.rotation.value(-1.1);
    expected_root.profile.output_dpi.value(1600);
    expected_root.profile.anisotropy.value(5.1);
    expected_root.profile.filter_halflife.value(200);

    auto& synchronous = std::get<curve_config_t<curves::synchronous_config_t>>(expected_root.profile.curves.configs);
    synchronous.interpretation.value(curves::curve_interpretation_t::gain);
    synchronous.common.scale.input.value(2.0);
    synchronous.common.scale.output.value(5.0);
    synchronous.common.offset.begin.value(1.0);
    synchronous.common.offset.width.value(1.5);
    synchronous.common.offset.continuity.value(transitions::continuity_t::c1);
    synchronous.common.anchor.mode.value(anchor_mode_t::fixed);
    synchronous.common.anchor.height.value(1.2);
    synchronous.common.ceiling.height.value(128.0);
    synchronous.common.ceiling.width.value(7.0);
    synchronous.specific.motivity.value(100.0);
    synchronous.specific.gamma.value(2.5);
    synchronous.specific.smooth.value(0.25);
    synchronous.specific.sync_speed.value(2.75);

    auto& log_normal = std::get<curve_config_t<curves::log_normal_config_t>>(expected_root.profile.curves.configs);
    log_normal.common.scale.input.value(6.0);
    log_normal.common.scale.output.value(9.0);
    log_normal.common.offset.begin.value(2.0);
    log_normal.common.offset.width.value(2.5);
    log_normal.common.offset.continuity.value(transitions::continuity_t::c3);
    log_normal.common.anchor.mode.value(anchor_mode_t::fixed);
    log_normal.common.anchor.height.value(3.2);
    log_normal.common.ceiling.height.value(256.0);
    log_normal.common.ceiling.width.value(11.0);
    log_normal.specific.baseline.value(5.0);
    log_normal.specific.limit.value(10.0);
    log_normal.specific.accel_peak.value(7.0);
    log_normal.specific.max_accel.value(11.0);

    auto& smooth_gain = std::get<curve_config_t<curves::smooth_gain_config_t>>(expected_root.profile.curves.configs);
    smooth_gain.interpretation.value(curves::curve_interpretation_t::sensitivity);
    smooth_gain.common.scale.input.value(3.0);
    smooth_gain.common.scale.output.value(7.0);
    smooth_gain.common.offset.begin.value(4.0);
    smooth_gain.common.offset.width.value(3.5);
    smooth_gain.common.offset.continuity.value(transitions::continuity_t::cinfinity);
    smooth_gain.common.anchor.mode.value(anchor_mode_t::fixed);
    smooth_gain.common.anchor.height.value(4.2);
    smooth_gain.common.ceiling.height.value(512.0);
    smooth_gain.common.ceiling.width.value(13.0);
    smooth_gain.specific.v_50.value(12.0);
    smooth_gain.specific.g_t.value(0.75);
    smooth_gain.specific.g_f.value(3.0);
    smooth_gain.specific.elasticity.value(1.25);

    auto& saturating_ramp
        = std::get<curve_config_t<curves::saturating_ramp_config_t>>(expected_root.profile.curves.configs);
    saturating_ramp.interpretation.value(curves::curve_interpretation_t::gain);
    saturating_ramp.common.scale.input.value(4.0);
    saturating_ramp.common.scale.output.value(8.0);
    saturating_ramp.common.offset.begin.value(5.0);
    saturating_ramp.common.offset.width.value(4.5);
    saturating_ramp.common.offset.continuity.value(transitions::continuity_t::c1);
    saturating_ramp.common.anchor.mode.value(anchor_mode_t::fixed);
    saturating_ramp.common.anchor.height.value(5.2);
    saturating_ramp.common.ceiling.height.value(384.0);
    saturating_ramp.common.ceiling.width.value(17.0);
    saturating_ramp.specific.baseline.value(0.0);
    saturating_ramp.specific.limit.value(4.0);
    saturating_ramp.specific.slope.value(0.3);
    saturating_ramp.specific.sharpness.value(2.5);
    saturating_ramp.specific.profile.value(curves::saturating_ramp_profile_t::arctan);

    // graphs no longer same
    EXPECT_NE(expected_root, actual_root);

    // round trip expected into actual
    auto out = std::ostringstream{};
    auto serializer = serializer_t{};
    serializer(expected_root, out);

    auto in = std::istringstream{out.str()};
    auto deserializer = deserializer_t{};
    deserializer(in, actual_root);

    // graphs are same again
    EXPECT_EQ(expected_root, actual_root);
};

//
// curve sections
//

struct curve_section_test_t : Test
{
    static auto load_gamma(char const* document) -> float_t
    {
        auto root = root_t{};
        auto in = std::istringstream{document};
        serialization::tomlpp::deserializer_t{}(in, root);
        return std::get<0>(root.profile.curves.configs).specific.gamma.value();
    }
};

TEST_F(curve_section_test_t, loads_from_curves_section)
{
    EXPECT_EQ(load_gamma("[default_profile.curves.synchronous]\n"
                         "gamma = 7.0\n"),
        7.0);
}

// older files have an empty configs section beside the curves
TEST_F(curve_section_test_t, ignores_empty_configs_section)
{
    EXPECT_EQ(load_gamma("[default_profile.curves.configs]\n"
                         "[default_profile.curves.synchronous]\n"
                         "gamma = 7.0\n"),
        7.0);
}

struct curve_interpretation_config_test_t : Test
{
    curves_t curves;
};

TEST_F(curve_interpretation_config_test_t, synchronous_defaults_to_sensitivity)
{
    EXPECT_EQ(std::get<0>(curves.configs).interpretation.value(), curves::curve_interpretation_t::sensitivity);
}

TEST_F(curve_interpretation_config_test_t, log_normal_defaults_to_sensitivity)
{
    EXPECT_EQ(std::get<1>(curves.configs).interpretation.value(), curves::curve_interpretation_t::sensitivity);
}

TEST_F(curve_interpretation_config_test_t, smooth_gain_defaults_to_gain)
{
    EXPECT_EQ(std::get<2>(curves.configs).interpretation.value(), curves::curve_interpretation_t::gain);
}

TEST_F(curve_interpretation_config_test_t, saturating_ramp_defaults_to_sensitivity)
{
    EXPECT_EQ(std::get<3>(curves.configs).interpretation.value(), curves::curve_interpretation_t::sensitivity);
}

TEST_F(curve_interpretation_config_test_t, reflects_gain_name)
{
    EXPECT_EQ(reflection::to_string(curves::curve_interpretation_t::gain), "gain");
}

TEST_F(curve_interpretation_config_test_t, parses_sensitivity_name)
{
    EXPECT_EQ(reflection::from_string<curves::curve_interpretation_t>("sensitivity"),
        curves::curve_interpretation_t::sensitivity);
}

//
// offset
//

struct offset_config_test_t : Test
{
    offset_t sut;
};

TEST_F(offset_config_test_t, begin_defaults_to_zero)
{
    EXPECT_EQ(sut.begin.value(), 0.0);
}

TEST_F(offset_config_test_t, width_defaults_to_zero)
{
    EXPECT_EQ(sut.width.value(), 0.0);
}

TEST_F(offset_config_test_t, continuity_defaults_to_c2)
{
    EXPECT_EQ(sut.continuity.value(), transitions::continuity_t::c2);
}

struct offset_width_case_t
{
    char const* name;
    float_t authored;
    float_t expected;
};

struct offset_width_constraint_test_t : offset_config_test_t, WithParamInterface<offset_width_case_t>
{};

TEST_P(offset_width_constraint_test_t, constrains_width)
{
    sut.width.value(1.0);
    sut.width.value(GetParam().authored);
    EXPECT_EQ(sut.width.value(), GetParam().expected);
}

offset_width_case_t const offset_width_cases[] = {
    {"below_minimum", -std::numeric_limits<float_t>::denorm_min(), 0.0},
    {"minimum", 0.0, 0.0},
    {"above_minimum", std::numeric_limits<float_t>::denorm_min(), std::numeric_limits<float_t>::denorm_min()},
    {"maximum", 1000.0, 1000.0},
    {"above_maximum", 1000.5, 1000.0},
};
INSTANTIATE_TEST_SUITE_P(
    widths, offset_width_constraint_test_t, ValuesIn(offset_width_cases), test_name_generator_t<offset_width_case_t>{});

struct offset_serialization_test_t : Test
{
    static auto serialize(offset_t const& offset) -> std::string
    {
        auto root = root_t{};
        std::get<0>(root.profile.curves.configs).common.offset = offset;
        auto out = std::ostringstream{};
        serialization::tomlpp::serializer_t{}(root, out);
        return out.str();
    }

    static auto deserialize(std::string const& document, offset_t const& initial = {}) -> offset_t
    {
        auto root = root_t{};
        std::get<0>(root.profile.curves.configs).common.offset = initial;
        auto in = std::istringstream{document};
        serialization::tomlpp::deserializer_t{}(in, root);
        return std::get<0>(root.profile.curves.configs).common.offset;
    }

    static auto create_offset(float_t begin, float_t width, transitions::continuity_t continuity) -> offset_t
    {
        auto result = offset_t{};
        result.begin.value(begin);
        result.width.value(width);
        result.continuity.value(continuity);
        return result;
    }
};

// a missing setting keeps its default
TEST_F(offset_serialization_test_t, missing_section_loads_defaults)
{
    EXPECT_EQ(deserialize("[default_profile.curves.synchronous]\n"
                          "gamma = 7.0\n"),
        offset_t{});
}

TEST_F(offset_serialization_test_t, missing_width_and_continuity_load_defaults)
{
    EXPECT_EQ(deserialize("[default_profile.curves.synchronous.offset]\n"
                          "begin = 3.0\n"),
        create_offset(3.0, 0.0, transitions::continuity_t::c2));
}

// Files saved before width could be zero store a width of one. It is loaded as written, never as the new default.
TEST_F(offset_serialization_test_t, stored_width_is_not_replaced_by_default)
{
    EXPECT_EQ(deserialize("[default_profile.curves.synchronous.offset]\n"
                          "begin = 0.0\n"
                          "width = 1.0\n"),
        create_offset(0.0, 1.0, transitions::continuity_t::c2));
}

TEST_F(offset_serialization_test_t, unknown_continuity_is_rejected)
{
    EXPECT_THROW(static_cast<void>(deserialize("[default_profile.curves.synchronous.offset]\n"
                                               "continuity = \"c4\"\n")),
        serialization::parse_x);
}

struct offset_continuity_serialization_case_t
{
    char const* name;
    transitions::continuity_t continuity;
    transitions::continuity_t other; // replaced when loading
};

struct offset_continuity_serialization_test_t : offset_serialization_test_t,
                                                WithParamInterface<offset_continuity_serialization_case_t>
{
    offset_t const expected = create_offset(0.0, 0.0, GetParam().continuity);
    offset_t const initial = create_offset(2.0, 3.0, GetParam().other);
};

TEST_P(offset_continuity_serialization_test_t, serializes_name)
{
    auto const document = toml::parse(serialize(expected));
    EXPECT_EQ(
        document.at_path("default_profile.curves.synchronous.offset.continuity").value<std::string>(), GetParam().name);
}

TEST_P(offset_continuity_serialization_test_t, deserializes_name_with_zero_width)
{
    EXPECT_EQ(deserialize(std::format("[default_profile.curves.synchronous.offset]\n"
                                      "begin = 0.0\n"
                                      "width = 0.0\n"
                                      "continuity = \"{}\"\n",
                              GetParam().name),
                  initial),
        expected);
}

TEST_P(offset_continuity_serialization_test_t, round_trips_with_zero_width)
{
    EXPECT_EQ(deserialize(serialize(expected), initial), expected);
}

offset_continuity_serialization_case_t const offset_continuity_serialization_cases[] = {
    {"c1", transitions::continuity_t::c1, transitions::continuity_t::c2},
    {"c2", transitions::continuity_t::c2, transitions::continuity_t::c3},
    {"c3", transitions::continuity_t::c3, transitions::continuity_t::cinfinity},
    {"cinfinity", transitions::continuity_t::cinfinity, transitions::continuity_t::c1},
};
INSTANTIATE_TEST_SUITE_P(continuities, offset_continuity_serialization_test_t,
    ValuesIn(offset_continuity_serialization_cases), test_name_generator_t<offset_continuity_serialization_case_t>{});

} // namespace
} // namespace crv::model
