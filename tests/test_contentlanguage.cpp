// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include <catch2/catch_test_macros.hpp>

#include "services/platform/contentlanguage.h"
#include "services/platform/translator.h"

#include <QDate>

#include <QCoreApplication>
#include <QSettings>

#include <iterator>
#include <vector>

namespace {
// QSettings needs an org/app to write to; give the tests their own scope so a
// run never touches the real BATorrent preferences.
struct SettingsScope {
    SettingsScope()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("BATorrentTests"));
        QCoreApplication::setApplicationName(QStringLiteral("contentlanguage"));
        ContentLanguage::followApp();
    }
    ~SettingsScope() { ContentLanguage::followApp(); }
};
}

TEST_CASE("with no choice stored, content follows the app language", "[contentlanguage]")
{
    SettingsScope scope;
    REQUIRE(ContentLanguage::followsApp());

    Translator::instance().setLanguage(Translator::Portuguese);
    REQUIRE(ContentLanguage::current() == Translator::Portuguese);
    REQUIRE(ContentLanguage::releaseTag() == "PT");

    Translator::instance().setLanguage(Translator::English);
    REQUIRE(ContentLanguage::current() == Translator::English);
    REQUIRE(ContentLanguage::releaseTag() == "EN");
}

// The whole point of the module: English chrome, Portuguese content.
TEST_CASE("an explicit choice outranks the app language", "[contentlanguage]")
{
    SettingsScope scope;
    Translator::instance().setLanguage(Translator::English);
    ContentLanguage::set(Translator::Portuguese);

    REQUIRE_FALSE(ContentLanguage::followsApp());
    REQUIRE(ContentLanguage::current() == Translator::Portuguese);
    REQUIRE(ContentLanguage::releaseTag() == "PT");
    REQUIRE(ContentLanguage::tmdb() == "pt-BR");
    REQUIRE(ContentLanguage::subtitleCode() == "pt");
    REQUIRE(ContentLanguage::region() == "BR");

    ContentLanguage::followApp();
    REQUIRE(ContentLanguage::current() == Translator::English);
}

// A table one entry short reads past its end and silently degrades the newest
// language to English on the dub/sub axis.
TEST_CASE("every supported language has a code, Turkish included", "[contentlanguage]")
{
    SettingsScope scope;
    std::vector<Translator::Language> all;
    for (int i = 0; i < Translator::kLanguageCount; ++i)
        all.push_back(static_cast<Translator::Language>(i));
    for (Translator::Language l : all) {
        REQUIRE_FALSE(ContentLanguage::releaseTag(l).isEmpty());
        REQUIRE_FALSE(ContentLanguage::tmdb(l).isEmpty());
        REQUIRE_FALSE(ContentLanguage::subtitleCode(l).isEmpty());
        REQUIRE(ContentLanguage::tmdb(l).contains('-'));
        REQUIRE(ContentLanguage::subtitleCode(l).size() == 2);
        REQUIRE_FALSE(ContentLanguage::steam(l).isEmpty());
    }
    REQUIRE(ContentLanguage::steam(Translator::Portuguese) == "brazilian");
    REQUIRE(ContentLanguage::steam(Translator::Chinese) == "schinese");

    REQUIRE(ContentLanguage::releaseTag(Translator::Turkish) == "TR");
    REQUIRE(ContentLanguage::tmdb(Translator::Turkish) == "tr-TR");
    REQUIRE(ContentLanguage::subtitleCode(Translator::Turkish) == "tr");

    SECTION("only English maps to the English codes") {
        for (Translator::Language l : all) {
            if (l == Translator::English) continue;
            REQUIRE(ContentLanguage::releaseTag(l) != "EN");
            REQUIRE(ContentLanguage::tmdb(l) != "en-US");
            REQUIRE(ContentLanguage::steam(l) != "english");
        }
    }
}

TEST_CASE("each language maps to its exact content codes", "[contentlanguage]")
{
    SettingsScope scope;
    struct Row { Translator::Language lang; const char *code, *locale, *tag, *tmdb, *steam, *region; };
    const Row rows[] = {
        {Translator::English,    "en", "en_US", "EN", "en-US", "english",   "US"},
        {Translator::Portuguese, "pt", "pt_BR", "PT", "pt-BR", "brazilian", "BR"},
        {Translator::Chinese,    "zh", "zh_CN", "ZH", "zh-CN", "schinese",  "CN"},
        {Translator::Japanese,   "ja", "ja_JP", "JA", "ja-JP", "japanese",  "JP"},
        {Translator::Russian,    "ru", "ru_RU", "RU", "ru-RU", "russian",   "RU"},
        {Translator::Spanish,    "es", "es_ES", "ES", "es-ES", "spanish",   "ES"},
        {Translator::German,     "de", "de_DE", "DE", "de-DE", "german",    "DE"},
        {Translator::Ukrainian,  "uk", "uk_UA", "UK", "uk-UA", "ukrainian", "UA"},
        {Translator::Turkish,    "tr", "tr_TR", "TR", "tr-TR", "turkish",   "TR"},
        {Translator::Polish,     "pl", "pl_PL", "PL", "pl-PL", "polish",    "PL"},
    };
    STATIC_REQUIRE(std::size(rows) == Translator::kLanguageCount);
    auto &tr = Translator::instance();
    const auto before = tr.language();
    for (const Row &r : rows) {
        INFO(r.code);
        tr.setLanguage(r.lang);
        REQUIRE(tr.code() == QLatin1String(r.code));
        REQUIRE(tr.locale().name() == QLatin1String(r.locale));
        REQUIRE(ContentLanguage::releaseTag(r.lang) == QLatin1String(r.tag));
        REQUIRE(ContentLanguage::tmdb(r.lang) == QLatin1String(r.tmdb));
        REQUIRE(ContentLanguage::subtitleCode(r.lang) == QLatin1String(r.code));
        REQUIRE(ContentLanguage::steam(r.lang) == QLatin1String(r.steam));
        ContentLanguage::set(r.lang);
        REQUIRE(ContentLanguage::region() == QLatin1String(r.region));
    }
    tr.setLanguage(before);
}

TEST_CASE("a corrupt stored value falls back instead of crashing", "[contentlanguage]")
{
    SettingsScope scope;
    Translator::instance().setLanguage(Translator::German);

    QSettings().setValue(QStringLiteral("contentLanguage"), 999);
    REQUIRE(ContentLanguage::current() == Translator::German);

    QSettings().setValue(QStringLiteral("contentLanguage"), -3);
    REQUIRE(ContentLanguage::current() == Translator::German);

    QSettings().setValue(QStringLiteral("contentLanguage"), QStringLiteral("nonsense"));
    REQUIRE(ContentLanguage::current() == Translator::German);
}

// Dates follow the language picked in the app, not Windows': an English
// system with a Portuguese UI showed "28 Sep 2026" on a game page.
TEST_CASE("the app language maps to a locale for dates", "[contentlang]")
{
    auto &tr = Translator::instance();
    const auto before = tr.language();
    tr.setLanguage(Translator::Portuguese);
    REQUIRE(tr.locale().name() == QLatin1String("pt_BR"));
    REQUIRE(tr.locale().toString(QDate(2026, 9, 28), QStringLiteral("d MMM yyyy")).contains(QStringLiteral("set")));
    tr.setLanguage(Translator::German);
    REQUIRE(tr.locale().name() == QLatin1String("de_DE"));
    tr.setLanguage(before);
}

// Read before the UI language is applied: the addon seeding at startup asks for
// the content language then, and took English for a Portuguese install.
TEST_CASE("the saved app language is readable before it is applied", "[contentlanguage]")
{
    SettingsScope scope;
    QSettings().setValue(QStringLiteral("language"), int(Translator::Portuguese));
    REQUIRE(Translator::savedLanguage() == Translator::Portuguese);
    QSettings().setValue(QStringLiteral("language"), int(Translator::Turkish));
    REQUIRE(Translator::savedLanguage() == Translator::Turkish);
    QSettings().setValue(QStringLiteral("language"), int(Translator::Polish));
    REQUIRE(Translator::savedLanguage() == Translator::Polish);
    QSettings().remove(QStringLiteral("language"));
}

TEST_CASE("a system locale picks the language we ship for it", "[contentlanguage]")
{
    REQUIRE(Translator::forLocaleName(QStringLiteral("pl_PL")) == Translator::Polish);
    REQUIRE(Translator::forLocaleName(QStringLiteral("pt_BR")) == Translator::Portuguese);
    REQUIRE(Translator::forLocaleName(QStringLiteral("pt_PT")) == Translator::Portuguese);
    REQUIRE(Translator::forLocaleName(QStringLiteral("uk_UA")) == Translator::Ukrainian);
    REQUIRE(Translator::forLocaleName(QStringLiteral("zh_Hant_TW")) == Translator::Chinese);
    REQUIRE(Translator::forLocaleName(QStringLiteral("en_GB")) == Translator::English);
    REQUIRE(Translator::forLocaleName(QStringLiteral("fr_FR")) == Translator::English);
    REQUIRE(Translator::forLocaleName(QString()) == Translator::English);
    REQUIRE(Translator::codeOf(Translator::Polish) == QLatin1String("pl"));
}

// A newer build's language read by an older one (or a hand-edited registry)
// used to index the code table past its end.
TEST_CASE("an out-of-range stored language is English", "[contentlanguage]")
{
    SettingsScope scope;
    REQUIRE(Translator::fromIndex(Translator::Polish) == Translator::Polish);
    REQUIRE(Translator::fromIndex(Translator::kLanguageCount) == Translator::English);
    REQUIRE(Translator::fromIndex(-1) == Translator::English);

    QSettings().setValue(QStringLiteral("language"), 42);
    REQUIRE(Translator::savedLanguage() == Translator::English);
    QSettings().remove(QStringLiteral("language"));

    auto &tr = Translator::instance();
    const auto before = tr.language();
    tr.setLanguage(static_cast<Translator::Language>(42));
    REQUIRE(tr.language() == Translator::English);
    REQUIRE(tr.code() == QLatin1String("en"));
    tr.setLanguage(before);
}
