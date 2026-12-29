// SPDX-License-Identifier: MIT

/// \file
/// \brief qt i18n provider implementation
/// \copyright Copyright (C) 2026 Frank Secilia

#pragma once

#include <crv/i18n.hpp>
#include <crv/ui/qt/lib.hpp>
#include <QLocale>
#include <QString>
#include <QTranslator>

namespace crv::i18n::qt {

class qt_ui_api provider_t final : public provider_i
{
public:
    auto translate(char const* context, char const* source) const -> std::string override;
};

/// installs the translation for locale from directory, if there is one
///
/// Without one, the app still works, but shows its built-in English text. That is logged as a warning.
///
/// \pre translator outlives the application, or is removed from it first
/// \returns true if a translation was installed
qt_ui_api auto install_translation(QTranslator& translator, QLocale const& locale, QString const& directory) -> bool;

} // namespace crv::i18n::qt
