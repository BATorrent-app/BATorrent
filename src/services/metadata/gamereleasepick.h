// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef GAMERELEASEPICK_H
#define GAMERELEASEPICK_H

#include <QList>
#include <QString>

// Game release ranking: prefer curated catalog hits and newer builds over
// stale indexer torrents that still show a few seeders.
namespace GameReleasePick {

struct Candidate {
    bool fromCatalog = false;
    QString version;      // "3.2.2" or ""
    QString uploadDate;   // ISO-8601 or ""
    int seeders = 0;
    bool hasUri = true;   // magnet or direct http
    // Released by a group people pick games by (FitGirl, RUNE, Online-Fix…).
    // Outranks a version number: anyone can put "v1.4.1" in a name, and an
    // unknown uploader's newer build is how fakes get to the top.
    bool knownGroup = false;
    qint64 sizeBytes = 0;   // 0 = not said
    bool notGame = false;   // see otherThing
    int live = -1;          // seeds the trackers just counted; -1 = they were not asked, or did not answer
    bool official = false;  // the torrent on the group's own site, by its hash
    bool otherName = false; // see namesAnother
};

// Fewer than this, counted just now, is a download that may never end.
constexpr int kFewLive = 5;

// Whether a release's name says more than the game's: "Hollow Knight Silksong"
// on Hollow Knight's page, "Fallout 3 … New Vegas" on New Vegas's. Editions,
// years and what comes after the version do not count. words: the game's own.
bool namesAnother(const QString &release, const QStringList &words);

// Parse a game build version out of a release title ("v3.2.2", "3.2.2", "v1.3B").
QString parseVersion(const QString &title);

// strcmp-style on build strings: <0 if a older, 0 equal, >0 if a newer. Empty is oldest.
int compareVersions(const QString &a, const QString &b);

// strcmp-style on full candidates: <0 if a ranks worse, 0 equal, >0 if a ranks better.
int compareCandidates(const Candidate &a, const Candidate &b);

// What a release named after a game is when it is not the game for a PC:
// "extra" (its soundtrack, its art book), "console" (a Switch or Xbox copy), or
// "" when nothing says so. A repack that adds the soundtrack is the game.
QString otherThing(const QString &title, bool knownGroup);

// Under this many bytes a release cannot be the game the others are: 1/50 of
// the third largest. A crack, a patch or a page to click, listed with 70 GB
// repacks. Counted from the top because the fakes can be most of the list: 47
// of 59 for one edition of The Witcher 3, which made the middle size a fake's.
// 0 (no floor) with fewer than three sizes to go by.
qint64 sizeFloor(QList<qint64> sizes);

// Index of the best candidate, or -1 if none is usable. Nothing under the floor,
// and nothing the trackers say nobody shares.
int best(const QList<Candidate> &cands);

}

#endif
