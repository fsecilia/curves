// SPDX-License-Identifier: MIT

/// \file
/// \copyright Copyright (C) 2026 Frank Secilia

#include <crv/test/test.hpp>
#include <crv/ui/qt/i18n.hpp>
#include <crv/ui/qt/test_app.hpp>
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtGlobal>

namespace crv::i18n::qt {
namespace {

struct i18n_qt_integration_test_t : Test
{
    test_app_t const& test_app = test_app_t::instance();
    QTranslator translator;

    provider_t const provider{};
    provider_i const* prev_provider = nullptr;

    auto SetUp() -> void override
    {
        ASSERT_TRUE(translator.load(":/i18n/test.qm")) << "failed to load test translation resource";
        QCoreApplication::installTranslator(&translator);

        prev_provider = &i18n::provider(provider);
    }

    auto TearDown() -> void override
    {
        if (prev_provider != nullptr) i18n::provider(*prev_provider);

        QCoreApplication::removeTranslator(&translator);
    }
};

TEST_F(i18n_qt_integration_test_t, tr_translates_known_string)
{
    auto const actual = CRV_TR("actual");

    EXPECT_EQ("expected", actual);
}

TEST_F(i18n_qt_integration_test_t, tr_falls_back_to_source_on_unknown_string)
{
    auto const actual = CRV_TR("<unknown>");

    EXPECT_EQ("<unknown>", actual);
}

TEST_F(i18n_qt_integration_test_t, tr_c_translates_known_string)
{
    auto const actual = CRV_TR_C("test", "test_actual");

    EXPECT_EQ("test_expected", actual);
}

TEST_F(i18n_qt_integration_test_t, tr_c_falls_back_to_source_on_unknown_string)
{
    auto const actual = CRV_TR_C("test", "<unknown>");

    EXPECT_EQ("<unknown>", actual);
}

//
// install_translation
//

struct i18n_qt_install_translation_integration_test_t : Test
{
    test_app_t const& test_app = test_app_t::instance();
    QTemporaryDir directory;
    QTranslator translator;
    provider_t const provider{};
    scoped_provider_t const scoped_provider{provider};

    static inline auto warning = QString{};
    QtMessageHandler const prev_handler
        = qInstallMessageHandler([](QtMsgType type, QMessageLogContext const&, QString const& message) {
              if (type == QtWarningMsg) warning = message;
          });

    i18n_qt_install_translation_integration_test_t()
    {
        warning.clear();
        QFile::copy(":/i18n/test.qm", directory.filePath("de.qm"));
    }

    ~i18n_qt_install_translation_integration_test_t() override
    {
        QCoreApplication::removeTranslator(&translator);
        qInstallMessageHandler(prev_handler);
    }

    auto install(QLocale const& locale) -> bool { return install_translation(translator, locale, directory.path()); }
};

TEST_F(i18n_qt_install_translation_integration_test_t, translates_when_locale_is_available)
{
    ASSERT_TRUE(install(QLocale{QLocale::German, QLocale::Germany}));
    EXPECT_EQ("expected", CRV_TR("actual"));
}

TEST_F(i18n_qt_install_translation_integration_test_t, does_not_warn_when_locale_is_available)
{
    install(QLocale{QLocale::German, QLocale::Germany});
    EXPECT_EQ(warning, "");
}

TEST_F(i18n_qt_install_translation_integration_test_t, keeps_source_text_when_locale_is_unavailable)
{
    ASSERT_FALSE(install(QLocale{QLocale::French, QLocale::France}));
    EXPECT_EQ("actual", CRV_TR("actual"));
}

TEST_F(i18n_qt_install_translation_integration_test_t, warns_when_locale_is_unavailable)
{
    install(QLocale{QLocale::French, QLocale::France});
    EXPECT_EQ(warning, "No translation for locale fr_FR is available. Using English.");
}

} // namespace
} // namespace crv::i18n::qt
