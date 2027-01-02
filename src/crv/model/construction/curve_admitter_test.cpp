// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "curve_admitter.hpp"
#include <crv/test/test.hpp>
#include <gmock/gmock.h>
#include <iterator>
#include <limits>
#include <tuple>

namespace crv::model::construction {
namespace {

struct curve_admitter_test_t : Test
{
    curves_t curves;
    curve_config_t<curves::synchronous_config_t>& active = std::get<0>(curves.configs);
    curve_admitter_t const sut{};

    auto expect_admitted() const -> void { EXPECT_EQ(sut(curves), curve_admitter_t::result_t{}); }
    auto expect_rejected(curve_admission_error_t error) const -> void
    {
        EXPECT_EQ(sut(curves), curve_admitter_t::result_t{std::unexpected{error}});
    }
};

TEST_F(curve_admitter_test_t, admits_default_config)
{
    expect_admitted();
}

//
// curve selection
//

struct curve_admitter_selection_test_t : curve_admitter_test_t, WithParamInterface<curve_id_t>
{
    curve_admitter_selection_test_t() { curves.active.value(GetParam()); }
};

struct curve_admitter_registered_curve_test_t : curve_admitter_selection_test_t
{};

TEST_P(curve_admitter_registered_curve_test_t, admits_registered_curve)
{
    expect_admitted();
}

// Each of these specific configs has no curve. The admitter does not know that, whichever curve is active.
TEST_P(curve_admitter_registered_curve_test_t, leaves_specific_config_to_its_curve)
{
    std::get<1>(curves.configs).specific.accel_peak.value(0.0);
    std::get<2>(curves.configs).specific.g_f.value(0.5);
    std::get<3>(curves.configs).specific.limit.value(0.5);
    expect_admitted();
}

curve_id_t const registered_curves[]
    = {curve_id_t::synchronous, curve_id_t::log_normal, curve_id_t::smooth_gain, curve_id_t::saturating_ramp};
static_assert(std::size(registered_curves) == curves_count, "update registered_curves");
INSTANTIATE_TEST_SUITE_P(curves, curve_admitter_registered_curve_test_t, ValuesIn(registered_curves));

struct curve_admitter_invalid_curve_test_t : curve_admitter_selection_test_t
{};

TEST_P(curve_admitter_invalid_curve_test_t, rejects_curve_id_before_tuple_dispatch)
{
    expect_rejected(curve_admission_error_t::curve_id);
}

curve_id_t const invalid_curves[] = {static_cast<curve_id_t>(-1), curve_id_t::count_, static_cast<curve_id_t>(99)};
INSTANTIATE_TEST_SUITE_P(curves, curve_admitter_invalid_curve_test_t, ValuesIn(invalid_curves));

// a config can hold unsupported settings until its curve is selected
TEST_F(curve_admitter_test_t, ignores_configs_of_inactive_curves)
{
    std::get<1>(curves.configs).common.offset.begin.value(1.0);
    expect_admitted();
}

TEST_F(curve_admitter_test_t, checks_config_of_selected_curve)
{
    std::get<1>(curves.configs).common.offset.begin.value(1.0);
    curves.active.value(curve_id_t::log_normal);
    expect_rejected(curve_admission_error_t::unsupported_shaping);
}

//
// interpretation
//

struct curve_admitter_interpretation_test_t : curve_admitter_test_t, WithParamInterface<curves::curve_interpretation_t>
{};

TEST_P(curve_admitter_interpretation_test_t, admits_interpretation)
{
    active.interpretation.value(GetParam());
    expect_admitted();
}

INSTANTIATE_TEST_SUITE_P(interpretations, curve_admitter_interpretation_test_t,
    Values(curves::curve_interpretation_t::gain, curves::curve_interpretation_t::sensitivity));

TEST_F(curve_admitter_test_t, rejects_invalid_interpretation)
{
    active.interpretation.value(static_cast<curves::curve_interpretation_t>(99));
    expect_rejected(curve_admission_error_t::curve_interpretation);
}

//
// offset continuity
//

struct curve_admitter_continuity_test_t : curve_admitter_test_t, WithParamInterface<transitions::continuity_t>
{
    curve_admitter_continuity_test_t() { active.common.offset.continuity.value(GetParam()); }
};

struct curve_admitter_valid_continuity_test_t : curve_admitter_continuity_test_t
{};

TEST_P(curve_admitter_valid_continuity_test_t, admits_neutral_offset)
{
    active.common.offset.begin.value(0.0);
    active.common.offset.width.value(0.0);
    expect_admitted();
}

TEST_P(curve_admitter_valid_continuity_test_t, rejects_offset_begin)
{
    active.common.offset.begin.value(std::numeric_limits<float_t>::denorm_min());
    expect_rejected(curve_admission_error_t::unsupported_shaping);
}

TEST_P(curve_admitter_valid_continuity_test_t, rejects_offset_width)
{
    active.common.offset.width.value(std::numeric_limits<float_t>::denorm_min());
    expect_rejected(curve_admission_error_t::unsupported_shaping);
}

INSTANTIATE_TEST_SUITE_P(continuities, curve_admitter_valid_continuity_test_t,
    Values(transitions::continuity_t::c1, transitions::continuity_t::c2, transitions::continuity_t::c3,
        transitions::continuity_t::cinfinity));

struct curve_admitter_invalid_continuity_test_t : curve_admitter_continuity_test_t
{};

TEST_P(curve_admitter_invalid_continuity_test_t, rejects_neutral_offset)
{
    expect_rejected(curve_admission_error_t::offset_continuity);
}

INSTANTIATE_TEST_SUITE_P(continuities, curve_admitter_invalid_continuity_test_t,
    Values(static_cast<transitions::continuity_t>(-1), static_cast<transitions::continuity_t>(4),
        static_cast<transitions::continuity_t>(99)));

//
// common shaping
//

struct shaping_case_t
{
    char const* name;
    void (*author)(common_curve_config_t&);
};

struct curve_admitter_shaping_test_t : curve_admitter_test_t, WithParamInterface<shaping_case_t>
{
    curve_admitter_shaping_test_t() { GetParam().author(active.common); }
};

struct curve_admitter_supported_shaping_test_t : curve_admitter_shaping_test_t
{};

TEST_P(curve_admitter_supported_shaping_test_t, admits_shaping)
{
    expect_admitted();
}

auto fix_anchor(common_curve_config_t& config, float_t height) -> void
{
    config.anchor.mode.value(anchor_mode_t::fixed);
    config.anchor.height.value(height);
}

shaping_case_t const supported_shaping_cases[] = {
    {"input_scale", [](auto& config) { config.scale.input.value(2.0); }},
    {"output_scale", [](auto& config) { config.scale.output.value(2.0); }},
    {"negative_relative_height", [](auto& config) { config.anchor.height.value(-0.25); }},
    {"fixed_anchor_at_zero", [](auto& config) { fix_anchor(config, 0.0); }},
    {"fixed_anchor", [](auto& config) { fix_anchor(config, 0.25); }},
};
INSTANTIATE_TEST_SUITE_P(shaping, curve_admitter_supported_shaping_test_t, ValuesIn(supported_shaping_cases),
    test_name_generator_t<shaping_case_t>{});

struct curve_admitter_unsupported_shaping_test_t : curve_admitter_shaping_test_t
{};

TEST_P(curve_admitter_unsupported_shaping_test_t, rejects_shaping)
{
    expect_rejected(curve_admission_error_t::unsupported_shaping);
}

shaping_case_t const unsupported_shaping_cases[] = {
    {"offset_begin", [](auto& config) { config.offset.begin.value(1.0); }},
    {"offset_width", [](auto& config) { config.offset.width.value(1.0); }},
    {"offset_begin_and_width",
        [](auto& config) {
            config.offset.begin.value(1.0);
            config.offset.width.value(1.0);
        }},
    {"ceiling_height", [](auto& config) { config.ceiling.height.value(999.0); }},
    {"ceiling_width", [](auto& config) { config.ceiling.width.value(2.0); }},
};
INSTANTIATE_TEST_SUITE_P(shaping, curve_admitter_unsupported_shaping_test_t, ValuesIn(unsupported_shaping_cases),
    test_name_generator_t<shaping_case_t>{});

TEST_F(curve_admitter_test_t, rejects_invalid_positioning_mode)
{
    active.common.anchor.mode.value(static_cast<anchor_mode_t>(99));
    expect_rejected(curve_admission_error_t::positioning_mode);
}

TEST_F(curve_admitter_test_t, rejects_negative_fixed_anchor)
{
    fix_anchor(active.common, -std::numeric_limits<float_t>::denorm_min());
    expect_rejected(curve_admission_error_t::fixed_anchor_negative);
}

//
// precedence
//

TEST_F(curve_admitter_test_t, reports_interpretation_before_shaping)
{
    active.interpretation.value(static_cast<curves::curve_interpretation_t>(99));
    active.common.offset.begin.value(1.0);
    expect_rejected(curve_admission_error_t::curve_interpretation);
}

TEST_F(curve_admitter_test_t, reports_interpretation_before_continuity)
{
    active.interpretation.value(static_cast<curves::curve_interpretation_t>(99));
    active.common.offset.continuity.value(static_cast<transitions::continuity_t>(99));
    expect_rejected(curve_admission_error_t::curve_interpretation);
}

TEST_F(curve_admitter_test_t, reports_continuity_before_unsupported_shaping)
{
    active.common.offset.continuity.value(static_cast<transitions::continuity_t>(99));
    active.common.offset.begin.value(1.0);
    expect_rejected(curve_admission_error_t::offset_continuity);
}

TEST_F(curve_admitter_test_t, reports_unsupported_shaping_before_positioning)
{
    active.common.offset.begin.value(1.0);
    active.common.anchor.mode.value(static_cast<anchor_mode_t>(99));
    expect_rejected(curve_admission_error_t::unsupported_shaping);
}

} // namespace
} // namespace crv::model::construction
