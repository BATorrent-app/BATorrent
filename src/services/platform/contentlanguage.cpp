// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/platform/contentlanguage.h"

#include <QLocale>
#include <QSettings>

namespace {
// Absent (or out of range) means "whatever the app is set to": the behaviour
// every existing install had before this setting existed.
const char *kKey = "contentLanguage";

bool inRange(int v)
{
    return v >= 0 && v < Translator::kLanguageCount;
}
}

Translator::Language ContentLanguage::current()
{
    const QVariant v = QSettings().value(QString::fromLatin1(kKey));
    bool ok = false;
    const int i = v.toInt(&ok);
    if (ok && inRange(i)) return static_cast<Translator::Language>(i);
    // Until the UI language is applied, the one it is about to be: the addon
    // seeding asks this at startup before then, read English, and a Brazilian
    // install got Torrentio's Portuguese pack switched off.
    const Translator &t = Translator::instance();
    return t.languageApplied() ? t.language() : Translator::savedLanguage();
}

void ContentLanguage::set(Translator::Language lang)
{
    QSettings().setValue(QString::fromLatin1(kKey), static_cast<int>(lang));
}

void ContentLanguage::followApp()
{
    QSettings().remove(QString::fromLatin1(kKey));
}

bool ContentLanguage::followsApp()
{
    const QVariant v = QSettings().value(QString::fromLatin1(kKey));
    bool ok = false;
    const int i = v.toInt(&ok);
    return !(ok && inRange(i));
}

QString ContentLanguage::releaseTag(Translator::Language lang)
{
    return Translator::codeOf(lang).toUpper();
}

QString ContentLanguage::tmdb(Translator::Language lang)
{
    return Translator::localeNameOf(lang).replace(QLatin1Char('_'), QLatin1Char('-'));
}

QString ContentLanguage::subtitleCode(Translator::Language lang)
{
    return Translator::codeOf(lang);
}

QString ContentLanguage::steam(Translator::Language lang)
{
    switch (lang) {
    case Translator::Portuguese: return QStringLiteral("brazilian");
    case Translator::Chinese:    return QStringLiteral("schinese");
    case Translator::Japanese:   return QStringLiteral("japanese");
    case Translator::Russian:    return QStringLiteral("russian");
    case Translator::Spanish:    return QStringLiteral("spanish");
    case Translator::German:     return QStringLiteral("german");
    case Translator::Ukrainian:  return QStringLiteral("ukrainian");
    case Translator::Turkish:    return QStringLiteral("turkish");
    case Translator::Polish:     return QStringLiteral("polish");
    case Translator::English:    break;
    }
    return QStringLiteral("english");
}

QString ContentLanguage::releaseTag()   { return releaseTag(current()); }
QString ContentLanguage::tmdb()         { return tmdb(current()); }
QString ContentLanguage::subtitleCode() { return subtitleCode(current()); }
QString ContentLanguage::steam()        { return steam(current()); }

QString ContentLanguage::region()
{
    // An explicit content language is a deliberate statement about what the user
    // wants to watch; it outranks where the machine happens to be.
    if (followsApp()) {
        const QString sys = QLocale::system().name();       // e.g. "pt_BR"
        const int us = sys.indexOf(QLatin1Char('_'));
        if (us >= 0 && sys.size() >= us + 3) {
            const QString cc = sys.mid(us + 1, 2).toUpper();
            if (cc[0].isLetter() && cc[1].isLetter()) return cc;
        }
    }
    return Translator::localeNameOf(current()).section(QLatin1Char('_'), 1);
}
