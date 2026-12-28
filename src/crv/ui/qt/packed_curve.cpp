// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "packed_curve.hpp"
#include <crv/i18n.hpp>
#include <cassert>

Q_DECLARE_METATYPE(crv::qt::composed_curve_t)
Q_DECLARE_METATYPE(crv::qt::curve_preview_t)

namespace crv::qt {

auto pack_curve(composed_curve_t const& curve) -> QVariant
{
    return QVariant::fromValue(curve);
}

auto unpack_curve(QVariant const& variant) -> composed_curve_t
{
    assert(variant.metaType().id() == qMetaTypeId<composed_curve_t>());
    return *reinterpret_cast<composed_curve_t const*>(variant.data());
}

auto pack_curve_preview(curve_preview_t const& preview) -> QVariant
{
    return QVariant::fromValue(preview);
}

auto unpack_curve_preview(QVariant const& variant) -> curve_preview_t
{
    if (!variant.isValid()) return {};

    // Match the type exactly. QVariant otherwise converts what it can and returns a default value for the rest.
    auto const type = variant.metaType();
    if (type != QMetaType::fromType<curve_preview_t>())
    {
        return {curve_preview_failure_t{QString::fromStdString(
            CRV_TR_C("CurvePreview", "The preview received a value of unexpected type {}.", type.name()))}};
    }

    return variant.value<curve_preview_t>();
}

} // namespace crv::qt
