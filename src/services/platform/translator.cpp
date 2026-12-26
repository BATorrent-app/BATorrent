// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/platform/translator.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#include <iterator>

namespace {
struct LanguageInfo {
    const char *code;
    const char *locale;
    const char *qtCatalog;   // qt_<name>.qm in Qt's translations dir
};
constexpr LanguageInfo kLanguages[] = {
    {"en", "en_US", "en"},    {"pt", "pt_BR", "pt_BR"}, {"zh", "zh_CN", "zh_CN"},
    {"ja", "ja_JP", "ja"},    {"ru", "ru_RU", "ru"},    {"es", "es_ES", "es"},
    {"de", "de_DE", "de"},    {"uk", "uk_UA", "uk"},    {"tr", "tr_TR", "tr"},
    {"pl", "pl_PL", "pl"},
};
static_assert(std::size(kLanguages) == Translator::kLanguageCount,
              "one row per Translator::Language, in enum order");

const LanguageInfo &info(Translator::Language lang)
{
    return kLanguages[Translator::fromIndex(lang)];
}
}

Translator &Translator::instance()
{
    static Translator t;
    return t;
}

Translator::Translator()
{
    loadLanguage("en", m_englishFallback);
    m_strings = m_englishFallback;
}

void Translator::applySaved()
{
    setLanguage(savedLanguage());
}

Translator::Language Translator::fromIndex(int i)
{
    return i >= 0 && i < kLanguageCount ? static_cast<Language>(i) : English;
}

QString Translator::codeOf(Language lang)
{
    return QString::fromLatin1(info(lang).code);
}

QString Translator::localeNameOf(Language lang)
{
    return QString::fromLatin1(info(lang).locale);
}

Translator::Language Translator::forLocaleName(const QString &name)
{
    const QString lower = name.toLower();
    for (int i = 1; i < kLanguageCount; ++i)
        if (lower.startsWith(QLatin1String(kLanguages[i].code)))
            return static_cast<Language>(i);
    return English;
}

Translator::Language Translator::savedLanguage()
{
    QSettings s;
    if (s.contains("language"))
        return fromIndex(s.value("language").toInt());
    return forLocaleName(QLocale::system().name());
}

QString Translator::code() const
{
    return codeOf(m_lang);
}

QLocale Translator::locale() const
{
    return QLocale(localeNameOf(m_lang));
}

void Translator::setLanguage(Language lang)
{
    m_lang = fromIndex(lang);
    m_applied = true;
    // sizes and dates follow the app's language, not the system's
    QLocale::setDefault(locale());
    m_strings.clear();
    loadLanguage(code(), m_strings);

    // installTranslator/removeTranslator are QCoreApplication members: use the
    // base instance directly so we don't downcast qApp to QApplication (UB when
    // the app is a plain QCoreApplication, e.g. under the test harness).
    QCoreApplication *coreApp = QCoreApplication::instance();
    static QTranslator *qtTr = nullptr;
    if (qtTr) { coreApp->removeTranslator(qtTr); delete qtTr; }
    qtTr = new QTranslator;
    if (qtTr->load(QStringLiteral("qt_") + QLatin1String(info(m_lang).qtCatalog),
            QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        coreApp->installTranslator(qtTr);
    }
}

QString Translator::tr(const QString &key) const
{
    auto it = m_strings.constFind(key);
    if (it != m_strings.constEnd()) return it.value();
    auto fb = m_englishFallback.constFind(key);
    if (fb != m_englishFallback.constEnd()) return fb.value();
    return key;
}

void Translator::loadLanguage(const QString &code, QMap<QString, QString> &map)
{
    QFile f(QString(":/translations/%1.json").arg(code));
    if (!f.open(QIODevice::ReadOnly)) return;
    QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
        map[it.key()] = it.value().toString();
}
