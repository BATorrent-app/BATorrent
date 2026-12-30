// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#pragma once

#include <QString>
#include <QStringList>

// Classifies a release by how it delivers the *user's* language: dubbed
// audio, probably dubbed, original audio with subtitles, or none of these.
// This is the axis a viewer actually chooses on ("I want it dubbed" vs "I hate
// dubs, give me subs") and which a single "language" tag can't express.
// Relative to userLang: the same "Dublado PT-BR" release is Dubbed for a PT
// user and Original for a FR one.
namespace AudioMode {

// Maybe: something points at the user's language, but nothing says it. A bare
// "DUAL" is a second language without a name, so it is never more than this.
enum Mode { Original = 0, Subbed = 1, Maybe = 2, Dubbed = 3 };

// What is known of a release beyond its name.
struct Hints {
    // Anything else said about the same torrent, one per line: its name on
    // another site, the addon's language line ("Dual Audio / 🇬🇧 / 🇵🇹").
    QString more;
    QString site;           // the site(s) it was found on ("Comando")
    QString originalLang;   // the language the work was made in ("JA"), "" if unknown
    // The work's title in the user's language, only when the English and the
    // original ones are something else ("Esqueceram de Mim").
    QString localTitle;
};

// userLang is a 2-letter UI code ("PT", "ES", ...). Returns Original for EN
// (English content has no dub/sub axis for an English speaker) and for any
// language without a token table.
// namedLangs: the languages the name spells out (attrs' "langs"). When it
// names some besides English and not the user's, the release is in those: a
// bare "Dual" or "Sub" in it is about them.
Mode classify(const QString &releaseName, const QString &userLang,
              const QStringList &namedLangs = {}, const Hints &hints = {});

// Whether a release can be a dub in that language at all (see classify).
bool hasAxis(const QString &userLang);

// Whether the name says it is spoken in that language: German, Spanish, Polish
// or Turkish, the ones whose marks go beyond a word (false for the others).
bool spoken(const QString &releaseName, const QString &lang);

// Lower case, no accents, letters and digits only: how titles are compared.
QString squash(const QString &s);

// Stable string for the QML result map / filter ("dub" | "maybe" | "sub" | "original").
QString key(Mode m);

}
