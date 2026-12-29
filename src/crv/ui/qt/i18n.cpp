// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include "i18n.hpp"
#include <QCoreApplication>
#include <QDebug>

namespace crv::i18n::qt {

auto provider_t::translate(char const* context, char const* source) const -> std::string
{
    return QCoreApplication::translate(context == nullptr ? "" : context, source == nullptr ? "" : source)
        .toStdString();
}

auto install_translation(QTranslator& translator, QLocale const& locale, QString const& directory) -> bool
{
    if (!translator.load(locale, "", "", directory))
    {
        qWarning().noquote() << "No translation for locale" << locale.name() << "is available. Using English.";
        return false;
    }

    return QCoreApplication::installTranslator(&translator);
}

} // namespace crv::i18n::qt
