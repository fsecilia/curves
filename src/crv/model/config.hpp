// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/lib.hpp>
#include <crv/concepts.hpp>
#include <crv/curves/curve_interpretation_reflection.hpp>
#include <crv/model/curves.hpp>
#include <crv/reflection/constraints.hpp>
#include <crv/reflection/enum.hpp>
#include <crv/reflection/param.hpp>
#include <crv/transitions/continuity_reflection.hpp>
#include <crv/tuple.hpp>
#include <string>

namespace crv {
namespace model {

using namespace reflection;
using namespace constraints;

/// soft limit for both x and y
constexpr auto soft_limit = 1e3;

using float_param_t = param_t<float_t, static_t<float_t, 1.0 / soft_limit, soft_limit>>;

struct device_t
{
    param_t<std::string> name{"name", "default"};
    param_t<int_t, static_lower_bound_t<int_t, 0>> dpi{"dpi", 0};
    param_t<float_t, static_t<float_t, -360.0 + 1e-3, 360.0 - 1e-3>> rotation{"rotation", 0.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.name);
        inspector.inspect(self.dpi);
        inspector.inspect(self.rotation);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(device_t const&) const noexcept -> bool = default;
};

/// authored delay of a curve's onset
///
/// The curve is held at its origin up to begin, then eases in over width. The offset is neutral when both are zero,
/// and continuity has no effect then.
struct offset_t
{
    param_t<float_t, static_lower_bound_t<float_t, 0.0>> begin{"begin", 0.0};
    param_t<float_t, static_t<float_t, 0.0, soft_limit>> width{"width", 0.0};
    param_t<transitions::continuity_t> continuity{"continuity", transitions::continuity_t::c2};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.begin);
        inspector.inspect(self.width);
        inspector.inspect(self.continuity);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(offset_t const&) const noexcept -> bool = default;
};

enum class anchor_mode_t
{
    offset,
    fixed
};

struct anchor_t
{
    param_t<anchor_mode_t> mode{"mode", anchor_mode_t::offset};
    param_t<float_t, static_t<float_t, -soft_limit, soft_limit>> height{"height", 0.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.mode);
        inspector.inspect(self.height);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(anchor_t const&) const noexcept -> bool = default;
};

struct ceiling
{
    param_t<float_t, static_t<float_t, 0.0, soft_limit>> height{"height", soft_limit};
    float_param_t width{"width", 1.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.height);
        inspector.inspect(self.width);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(ceiling const&) const noexcept -> bool = default;
};

struct scale_t
{
    float_param_t input{"input", 1.0};
    float_param_t output{"output", 1.0};

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.input);
        inspector.inspect(self.output);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(scale_t const&) const noexcept -> bool = default;
};

struct common_curve_config_t
{
    scale_t scale;
    offset_t offset;
    anchor_t anchor;
    ceiling ceiling;

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect_section("scale", [&](auto&& section_inspector) { self.scale.reflect(section_inspector); });
        inspector.inspect_section("offset", [&](auto&& section_inspector) { self.offset.reflect(section_inspector); });
        inspector.inspect_section("anchor", [&](auto&& section_inspector) { self.anchor.reflect(section_inspector); });
        inspector.inspect_section(
            "ceiling", [&](auto&& section_inspector) { self.ceiling.reflect(section_inspector); });

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(common_curve_config_t const&) const noexcept -> bool = default;
};

template <typename t_specific_curve_config_t> struct curve_config_t
{
    using specific_curve_config_t = t_specific_curve_config_t;

    param_t<curves::curve_interpretation_t> interpretation{
        "interpretation", specific_curve_config_t::default_interpretation};
    common_curve_config_t common;
    specific_curve_config_t specific;

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.interpretation);
        self.common.reflect(inspector);
        self.specific.reflect(inspector);
        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(curve_config_t const&) const noexcept -> bool = default;
};

struct curves_t
{
    param_t<curve_id_t> active{"active", curve_id_t::synchronous};

    using configs_t = tuple::transform_t<curve_configs_t, curve_config_t>;
    configs_t configs;

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.active);
        tuple::enumerate(self.configs, [&](int_t id, auto&& curve_config) {
            auto const curve_id = static_cast<curve_id_t>(id);
            inspector.inspect_section(*reflection::to_string(curve_id),
                [&](auto&& section_inspector) { curve_config.reflect(section_inspector); });
        });

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(curves_t const&) const noexcept -> bool = default;
};

struct profile_t
{
    param_t<int_t, static_lower_bound_t<int_t, 0>> output_dpi{"output_dpi", 1000};
    float_param_t anisotropy{"anisotropy", 1.0};

    // milliseconds; zero disables filtering
    param_t<float_t, static_t<float_t, 0.0, 1000.0>> filter_halflife{"filter_halflife", 2.0};

    curves_t curves;

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.output_dpi);
        inspector.inspect(self.anisotropy);
        inspector.inspect(self.filter_halflife);

        inspector.inspect_section("curves", [&](auto&& section_inspector) { self.curves.reflect(section_inspector); });

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(profile_t const&) const noexcept -> bool = default;
};

struct root_t
{
    param_t<int_t, static_lower_bound_t<int_t, 0>> version{"version", 1};

    param_t<std::string> active_device{"active_device", "default_device"};
    device_t device;

    param_t<std::string> active_profile{"active_profile", "default_profile"};
    profile_t profile;

    template <typename self_t, typename inspector_t>
    constexpr auto reflect(this self_t&& self, inspector_t&& inspector) -> decltype(auto)
    {
        inspector.inspect(self.version);

        inspector.inspect(self.active_device);
        inspector.inspect_section(
            self.active_device.value(), [&](auto&& section_inspector) { self.device.reflect(section_inspector); });

        inspector.inspect(self.active_profile);
        inspector.inspect_section(
            self.active_profile.value(), [&](auto&& section_inspector) { self.profile.reflect(section_inspector); });

        return std::forward<inspector_t>(inspector);
    }

    constexpr auto operator==(root_t const&) const noexcept -> bool = default;
};

} // namespace model

namespace reflection {

template <> struct enum_t<model::anchor_mode_t>
{
    static constexpr auto map = sequential_enum_name_map<model::anchor_mode_t>("offset", "fixed");
};

} // namespace reflection

} // namespace crv
