// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "session_view.hpp"
#include <crv/i18n.hpp>
#include <crv/math/fixed/float_conversions.hpp>
#include <crv/overloaded.hpp>
#include <crv/pipeline/configuration/construction/authored_validator.hpp>
#include <crv/pipeline/configuration/construction/gain_compiler.hpp>
#include <crv/pipeline/validator.hpp>
#include <crv/spline/construction/error.hpp>
#include <crv/spline/construction/residual_error.hpp>
#include <crv/spline/construction/segment_polynomial_error.hpp>
#include <crv/ui/qt/status_message_markup.hpp>
#include <crv/ui/qt/target_diagnostic_message.hpp>
#include <cassert>
#include <format>
#include <string>
#include <system_error>
#include <utility>
#include <variant>

namespace crv::qt {
namespace {

using compiler_error_t = pipeline::configuration::compiler_t::error_t;
using authored_error_t = std::variant_alternative_t<0, compiler_error_t>;
using gain_error_t = std::variant_alternative_t<1, compiler_error_t>;
using runtime_error_t = std::variant_alternative_t<2, compiler_error_t>;

// Each diagnostic that fitting adds is named, not looked up by its position. A name that the compiler does not report
// leaves its handler unused. The rest come from the target, and a missing handler for one of those does not compile.
using scalar_t = gain_error_t::scalar_t;
using x_t = gain_error_t::x_t;
using spline_error_t = spline::spline_construction_error_t<x_t>;
using polynomial_error_t = spline::segment_polynomial_error_t<scalar_t, x_t>;
using residual_error_t = spline::residual_error_t<scalar_t, x_t>;

static auto authored_error_message(authored_error_t const& result) -> QString
{
    using error_t = pipeline::configuration::construction::authored_validation_error_t;
    switch (result.error)
    {
        case error_t::none: break;
        case error_t::dpi: return QString::fromStdString(CRV_TR("Device DPI must be greater than zero."));
        case error_t::output_dpi:
            return QString::fromStdString(CRV_TR("Output DPI is outside the supported range for this device DPI."));
        case error_t::filter_half_life_underflow:
            return QString::fromStdString(CRV_TR("Filter half-life is too small to represent at runtime."));
    }

    assert(false && "unexpected successful authored validation result in compiler error");
    return QString::fromStdString(CRV_TR("Authored configuration validation failed."));
}

// reports the interval as scalars, then as raw fixed values in case narrow endpoints round to the same scalar
static auto polynomial_error_message(polynomial_error_t const& error) -> QString
{
    auto const left = from_fixed<polynomial_error_t::scalar_t>(error.left);
    auto const right = from_fixed<polynomial_error_t::scalar_t>(error.right);

    using enum spline::segment_polynomial_error_reason_t;
    switch (error.reason)
    {
        case left_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the scaled transfer slope at the start of the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case right_tangent_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the scaled transfer slope at the end of the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case normalized_coefficient_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the degree {} normalized coefficient on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    error.degree.value(), left, right, error.left.value, error.right.value));
        case local_coefficient_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not build the acceleration curve: the degree {} local coefficient on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    error.degree.value(), left, right, error.left.value, error.right.value));
    }
    std::unreachable();
}

// reports coordinates as scalars, then as raw fixed values in case nearby coordinates round to the same scalar
static auto residual_error_message(residual_error_t const& error) -> QString
{
    using scalar_t = residual_error_t::scalar_t;
    auto const left = from_fixed<scalar_t>(error.left);
    auto const right = from_fixed<scalar_t>(error.right);
    auto const sample = [&] { return from_fixed<scalar_t>(error.sample.value()); };
    auto const sample_raw = [&] { return error.sample.value().value; };

    using enum spline::residual_error_reason_t;
    switch (error.reason)
    {
        case standard_node_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the relative sample position {} on the "
                       "interval from {} to {} (raw {} to {}) is not strictly between 0 and 1.",
                    error.value, left, right, error.left.value, error.right.value));
        case approximation_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the approximated gain at input {} (raw {}) "
                       "on the interval from {} to {} (raw {} to {}) is not finite.",
                    sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case metric_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the gain error {} at input {} (raw {}) on "
                       "the interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case weight_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the error weight {} at input {} (raw {}) "
                       "on the interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, sample(), sample_raw(), left, right, error.left.value, error.right.value));
        case weighted_error_not_finite:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the weighted gain error on the interval "
                       "from {} to {} (raw {} to {}) is not finite.",
                    left, right, error.left.value, error.right.value));
        case published_metric_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured gain error {} on the interval "
                       "from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
        case published_weighted_error_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured weighted gain error {} on the "
                       "interval from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
        case published_scale_invalid:
            return QString::fromStdString(
                CRV_TR("Could not measure the acceleration curve's error: the measured gain scale {} on the interval "
                       "from {} to {} (raw {} to {}) is not finite and nonnegative.",
                    error.value, left, right, error.left.value, error.right.value));
    }
    std::unreachable();
}

static auto gain_error_message(gain_error_t const& error) -> QString
{
    return std::visit(
        overloaded_t{
            [](polynomial_error_t const& detail) { return polynomial_error_message(detail); },
            [](residual_error_t const& detail) { return residual_error_message(detail); },
            [](spline_error_t const& detail) {
                using reason_t = spline::spline_construction_error_reason_t;
                switch (detail.reason)
                {
                    case reason_t::invalid_seed_partition:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: a critical point is out of order or out of range."));
                    case reason_t::segment_budget_exhausted:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: segment budget exhausted."));
                    case reason_t::minimum_interval_width:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: minimum interval width reached."));
                    case reason_t::gain_anchor_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: a gain anchor is not representable."));
                    case reason_t::segment_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: no safe segment encoding was found."));
                    case reason_t::locator_not_representable:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: the segment locator is not representable."));
                    case reason_t::tangent_not_representable:
                        return QString::fromStdString(
                            CRV_TR("Could not build the acceleration curve: the final tangent is not representable."));
                    case reason_t::final_gain_decreasing:
                        return QString::fromStdString(CRV_TR(
                            "Could not build the acceleration curve: gain is falling at the end of the domain."));
                }
                assert(false && "unexpected spline construction failure");
                return QString::fromStdString(CRV_TR("Could not build the acceleration curve."));
            },
            [](auto const& detail) { return target_diagnostic_message(detail); },
        },
        error.detail);
}

static auto runtime_error_message(runtime_error_t const& result) -> QString
{
    using error_t = pipeline::runtime_config_validation_error_t;
    switch (result.error)
    {
        case error_t::none: break;
        case error_t::velocity_scale:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived velocity scale."));
        case error_t::output_scale:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived output scale."));
        case error_t::half_life:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the derived filter half-life."));
        case error_t::output_transform_rotation_component:
            return QString::fromStdString(CRV_TR("Runtime validation rejected an output rotation component."));
        case error_t::output_transform_anisotropy_component:
            return QString::fromStdString(CRV_TR("Runtime validation rejected an output anisotropy component."));
        case error_t::output_transform_rotation_norm:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output rotation norm."));
        case error_t::output_transform_anisotropy_norm:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output anisotropy norm."));
        case error_t::output_transform_orthogonality:
            return QString::fromStdString(CRV_TR("Runtime validation rejected output-transform orthogonality."));
        case error_t::output_transform_determinant:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the output-transform determinant."));
        case error_t::spline_locator:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the acceleration-curve locator."));
        case error_t::spline_segment:
            return QString::fromStdString(
                CRV_TR("Runtime validation rejected acceleration-curve segment {}.", result.segment_index));
        case error_t::spline_tangent:
            return QString::fromStdString(CRV_TR("Runtime validation rejected the acceleration-curve tangent."));
        case error_t::spline_tangent_anchor:
            return QString::fromStdString(
                CRV_TR("Runtime validation rejected tangent anchor segment {}.", result.segment_index));
    }

    assert(false && "unexpected successful runtime validation result in compiler error");
    return QString::fromStdString(CRV_TR("Runtime configuration validation failed."));
}

} // namespace

auto compiler_error_message(compiler_error_t const& error) -> QString
{
    return std::visit(overloaded_t{
                          [](authored_error_t const& detail) { return authored_error_message(detail); },
                          [](gain_error_t const& detail) { return gain_error_message(detail); },
                          [](runtime_error_t const& detail) { return runtime_error_message(detail); },
                      },
        error);
}

auto session_status_markup(session_status_t const& status) -> QString
{
    auto result = status_message_markup(status.message());
    if (auto const& failure = status.save_failure()) { result += status_message_markup(*failure); }
    if (auto const& diagnostic = status.diagnostic()) { result += status_message_markup(*diagnostic); }
    return result;
}

session_view_t::session_view_t(session_model_t model) noexcept : model_{std::move(model)}
{}

auto session_view_t::open() -> open_result_t
{
    auto session = pipeline::control::session_t::open();
    if (!session) return std::unexpected{std::move(session.error())};

    auto result = std::unique_ptr<session_view_t>{new session_view_t{session_model_t{std::move(*session)}}};
    result->refresh();
    return result;
}

auto session_view_t::control_error_message(pipeline::control::error_t const& error) -> QString
{
    using error_t = pipeline::control::error_code_t;
    auto message = QString{};
    switch (error.code)
    {
        case error_t::endpoint_open_failed:
            message = QString::fromStdString(CRV_TR("Could not open the Curves control endpoint."));
            break;
        case error_t::enumeration_failed:
            message = QString::fromStdString(CRV_TR("Could not enumerate live Curves devices."));
            break;
        case error_t::attachment_unavailable:
            message = QString::fromStdString(CRV_TR("The selected live device is no longer available."));
            break;
        case error_t::apply_rejected:
            message = QString::fromStdString(CRV_TR("The kernel rejected the runtime configuration."));
            break;
        case error_t::apply_failed:
            message = QString::fromStdString(CRV_TR("Could not apply the runtime configuration."));
            break;
        case error_t::bypass_unsupported:
            message = QString::fromStdString(
                CRV_TR("The Curves driver does not support independent bypass. Update the driver."));
            break;
        case error_t::bypass_failed:
            message = QString::fromStdString(CRV_TR("Could not disable acceleration for the selected device."));
            break;
    }

    if (error.native_error != 0)
    {
        auto const native_message
            = std::error_code{static_cast<int>(error.native_error), std::generic_category()}.message();
        message += QString::fromStdString(CRV_TR("\nerrno {}: {}", error.native_error, native_message));
    }
    return message;
}

auto session_view_t::attachment_labels() const -> QStringList
{
    auto result = QStringList{};
    result.reserve(static_cast<qsizetype>(model_.attachments().size()));
    for (auto const& attachment : model_.attachments())
    {
        result.append(QString::fromStdString(
            std::format("{} — {:04x}:{:04x}", attachment.sysname, attachment.vendor, attachment.product)));
    }
    return result;
}

auto session_view_t::selected_attachment_index() const noexcept -> int
{
    return static_cast<int>(model_.selected_attachment_index());
}

auto session_view_t::has_selected_attachment() const noexcept -> bool
{
    return model_.has_selected_attachment();
}

auto session_view_t::refresh_model() -> std::optional<pipeline::control::error_t>
{
    auto const result = model_.refresh();
    if (!result) return result.error();

    emit attachmentsChanged();
    emit selectedAttachmentChanged();
    return std::nullopt;
}

auto session_view_t::refresh() -> void
{
    if (auto const error = refresh_model())
    {
        show_error(control_error_message(*error));
        return;
    }

    if (model_.attachments().empty())
    {
        show_info(QString::fromStdString(CRV_TR("No live Curves devices are attached.")));
        return;
    }
    if (!model_.has_selected_attachment())
    {
        show_info(QString::fromStdString(CRV_TR("Select a live device to enable Apply and Disable.")));
        return;
    }
    clear_status();
}

auto session_view_t::selectAttachment(int index) -> void
{
    auto const previous = model_.selected_attachment_index();
    model_.set_selected_attachment_index(static_cast<int_t>(index));
    if (previous == model_.selected_attachment_index()) return;
    emit selectedAttachmentChanged();

    auto next = status_;
    next.change_attachment(model_.has_selected_attachment());
    set_status(std::move(next));
}

auto session_view_t::disable() -> bool
{
    if (!model_.has_selected_attachment())
    {
        show_error(QString::fromStdString(CRV_TR("Select a live device before disabling acceleration.")));
        return false;
    }

    auto const result = model_.bypass();
    if (!result)
    {
        present_control_error(result.error());
        return false;
    }

    clear_status();
    return true;
}

auto session_view_t::apply(model::device_t const& device, model::profile_t const& profile) -> bool
{
    if (!model_.has_selected_attachment())
    {
        show_error(QString::fromStdString(CRV_TR("Select a live device before applying configuration.")));
        return false;
    }

    auto const result = model_.apply(device, profile);
    if (result)
    {
        auto next = status_;
        next.show_applied(*result);
        set_status(std::move(next));
        return true;
    }

    present_apply_error(result.error());
    return false;
}

auto session_view_t::present_apply_error(session_model_t::apply_result_t::error_type const& error) -> void
{
    std::visit(overloaded_t{
                   [&](compiler_error_t const& detail) { show_configuration_error(compiler_error_message(detail)); },
                   [&](pipeline::control::error_t const& detail) { present_control_error(detail); },
               },
        error);
}

// presents a control failure and invalidates a vanished attachment selection
auto session_view_t::present_control_error(pipeline::control::error_t const& error) -> void
{
    auto message = control_error_message(error);
    if (error.code == pipeline::control::error_code_t::attachment_unavailable)
    {
        auto const previous_selection = model_.selected_attachment_index();
        model_.clear_selected_attachment();
        if (previous_selection != model_.selected_attachment_index()) emit selectedAttachmentChanged();

        if (auto const refresh_error = refresh_model())
        {
            message += QString::fromStdString(CRV_TR("\n\nRefreshing the live device list also failed:\n"));
            message += control_error_message(*refresh_error);
        }
    }
    show_error(std::move(message));
}

auto session_view_t::report_saved() -> void
{
    auto next = status_;
    next.show_saved();
    set_status(std::move(next));
}

auto session_view_t::report_save_failure(QString const& detail) -> void
{
    auto next = status_;
    next.show_save_failure(detail);
    set_status(std::move(next));
}

auto session_view_t::report_configuration_changed() -> void
{
    auto next = status_;
    next.change_configuration();
    set_status(std::move(next));
}

auto session_view_t::set_status(session_status_t next) -> void
{
    if (status_ == next) return;
    status_ = std::move(next);
    emit statusChanged();
}

auto session_view_t::clear_status() -> void
{
    auto next = status_;
    next.clear();
    set_status(std::move(next));
}

auto session_view_t::show_info(QString text) -> void
{
    auto next = status_;
    next.show_info(std::move(text));
    set_status(std::move(next));
}

auto session_view_t::show_error(QString text) -> void
{
    auto next = status_;
    next.show_error(std::move(text));
    set_status(std::move(next));
}

auto session_view_t::show_configuration_error(QString text) -> void
{
    auto next = status_;
    next.show_configuration_error(std::move(text));
    set_status(std::move(next));
}

} // namespace crv::qt
