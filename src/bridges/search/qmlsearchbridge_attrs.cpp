// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// QmlSearchBridge: release-name attrs + trust fill.

#include "bridges/search/qmlsearchbridge.h"
#include "services/discovery/deadreleases.h"
#include "bridges/search/qmlsearchbridge_util.h"
#include "torrent/iengine.h"
#include "services/metadata/audiomode.h"
#include "services/metadata/episodegroup.h"
#include "services/metadata/metadataresolver.h"
#include "services/discovery/discoveryservice.h"
#include "services/downloads/httpdownloadmanager.h"
#include "services/downloads/filehostresolver.h"
#include "services/metadata/nameparser.h"
#include "services/metadata/releasegroup.h"
#include "services/metadata/releasepick.h"
#include "services/metadata/gamereleasepick.h"
#include "services/metadata/searchranker.h"
#include "services/metadata/releasetrust.h"
#include "services/integrations/rssmanager.h"
#include "services/discovery/addonmanager.h"
#include "services/platform/utils.h"
#include "services/platform/contentlanguage.h"
#include "services/platform/translator.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <algorithm>

QString QmlSearchBridge::detectReleaseGroup(const QString &name)
{
    return ReleaseGroup::detect(name);
}

bool QmlSearchBridge::isKnownGroup(const QString &group) const
{
    return ReleaseGroup::isKnown(group);
}

bool QmlSearchBridge::hear(const QString &hash, const QString &more, const QString &site)
{
    if (hash.isEmpty()) return false;
    const bool known = m_heard.contains(hash);
    Heard &h = m_heard[hash];
    bool news = false;
    if (!more.isEmpty() && !h.more.contains(more)) { h.more << more; news = true; }
    if (!site.isEmpty() && !h.sites.contains(site)) { h.sites << site; news = true; }
    return known && news;
}

AudioMode::Hints QmlSearchBridge::hintsFor(const QVariantMap &row) const
{
    AudioMode::Hints hints;
    const Heard h = m_heard.value(row.value(QStringLiteral("coverHash")).toString());
    hints.more = h.more.join(QLatin1Char('\n'));
    hints.site = h.sites.join(QLatin1Char('\n'));
    hints.localTitle = m_workLocalTitle;
    // A film made in Portuguese is in Portuguese; a row the indexers padded the
    // search with is another film, and says nothing.
    if (m_workOriginalLang != ContentLanguage::releaseTag()) { hints.originalLang = m_workOriginalLang; return hints; }
    bool thisWork = row.value(QStringLiteral("fromAddon")).toBool() || row.value(QStringLiteral("byId")).toBool();
    if (!thisWork) {
        const QString name = AudioMode::squash(row.value(QStringLiteral("name")).toString());
        for (const QString &t : m_activeTitles) {   // "Tropa de Elite" is also "Elite Squad"
            const QString title = AudioMode::squash(t);
            thisWork = thisWork || (title.size() > 3 && name.contains(title));
        }
    }
    if (thisWork) hints.originalLang = m_workOriginalLang;
    return hints;
}

void QmlSearchBridge::readAudioAgain(const QSet<QString> &hashes)
{
    for (QVariant &v : m_results) {
        QVariantMap m = v.toMap();
        if (!hashes.isEmpty() && !hashes.contains(m.value(QStringLiteral("coverHash")).toString())) continue;
        const QString imdb = m.value(QStringLiteral("imdbId")).toString();
        if (!imdb.isEmpty()) m[QStringLiteral("byId")] = imdb == m_workImdbId;
        const QString full = m.value(QStringLiteral("fullName")).toString();   // a game's, with its version
        fillMediaAttrs(m, full.isEmpty() ? m.value(QStringLiteral("name")).toString() : full, hintsFor(m));
        v = m;
    }
}

QString QmlSearchBridge::dubTag() const
{
    return AudioMode::hasAxis(ContentLanguage::releaseTag()) ? ContentLanguage::tmdb().toUpper() : QString();
}

bool QmlSearchBridge::sourcesSettled() const
{
    if (m_searching || m_detailsPending || !m_addonEpisodesWaiting.isEmpty()) return false;
    if (m_addonRowsFlush && m_addonRowsFlush->isActive()) return false;   // answered, not listed yet
    if (m_workImdbId.isEmpty()) return true;
    for (auto it = m_streamsPending.cbegin(); it != m_streamsPending.cend(); ++it)
        if (it.value() > 0 && it.key().section(QLatin1Char(':'), 0, 0) == m_workImdbId) return false;
    return true;
}

void QmlSearchBridge::fillMediaAttrs(QVariantMap &m, const QString &name, const AudioMode::Hints &hints)
{
    // ~30 patterns × every result row: cache compiled regexes (keyed by the
    // literal's pointer; main-thread only).
    auto has = [&](const char *pat) {
        static QHash<const char *, QRegularExpression> cache;
        auto it = cache.find(pat);
        if (it == cache.end())
            it = cache.insert(pat, QRegularExpression(QLatin1String(pat),
                                                      QRegularExpression::CaseInsensitiveOption));
        return name.contains(*it);
    };
    if (m.value(QStringLiteral("quality")).toString().isEmpty()) {
        QString q;
        if (has("2160p|\\b4k\\b|\\buhd\\b")) q = QStringLiteral("4K");
        else if (has("1080p")) q = QStringLiteral("1080p");
        else if (has("720p")) q = QStringLiteral("720p");
        else if (has("480p|360p")) q = QStringLiteral("480p");
        m["quality"] = q;
    }
    QString src;
    if (has("remux")) src = QStringLiteral("Remux");
    else if (has("blu-?ray|\\bbdrip\\b|\\bbrrip\\b")) src = QStringLiteral("BluRay");
    else if (has("web-?dl|web-?rip|\\bweb\\b")) src = QStringLiteral("WEB");
    else if (has("\\bhdtv\\b|\\bpdtv\\b")) src = QStringLiteral("HDTV");
    else if (has("dvdrip|\\bdvd\\b")) src = QStringLiteral("DVD");
    else if (has("\\bcam\\b|hdcam|telesync|\\bts\\b")) src = QStringLiteral("CAM");
    m["source"] = src;
    QString codec;
    if (has("x265|h\\.?265|hevc")) codec = QStringLiteral("HEVC");
    else if (has("x264|h\\.?264|\\bavc\\b")) codec = QStringLiteral("x264");
    else if (has("av1")) codec = QStringLiteral("AV1");
    m["codec"] = codec;
    m["hdr"] = has("\\bhdr\\b|hdr10|dolby ?vision");

    // Spoken languages, parsed from the release name's audio tags. A release can
    // carry several (DUAL/MULTI), so we collect a list and let the search filter
    // match on membership: Torrentio-style. `lang` keeps the primary for the badge.
    QStringList langs;
    auto add = [&](const QString &c) { if (!langs.contains(c)) langs << c; };
    const bool dubbed = has("\\bdublado\\b|\\bdubbed\\b|\\bdual[ ._-]?(a|á)udio\\b|\\bnacional\\b|\\bdub\\b");
    // Torrentio and its kind mark a stream's languages with flags in its title,
    // after "Dual Audio" or "Multi Audio". After "Multi Subs" the flags are the
    // subtitles: a 4K Loki pack with Portuguese among its subtitles was taken
    // for a dub, and "next episode" fetched it after a dubbed episode.
    const bool flagsAreSubs = has("multi[ ._-]?subs?\\b");
    if (has("dublado|nacional|\\bpt[ ._-]?br\\b|\\bptbr\\b|portugu[eê]s|\\btuga\\b|leg(endado)?[ ._-]?pt")
        || (!flagsAreSubs && (name.contains(QStringLiteral("\U0001F1E7\U0001F1F7"))
                              || name.contains(QStringLiteral("\U0001F1F5\U0001F1F9")))))
        add(QStringLiteral("PT"));
    if (has("\\bcastellano\\b|espa[nñ]ol|\\blatino\\b|\\bspanish\\b|\\besp\\b") || AudioMode::spoken(name, QStringLiteral("ES")))
        add(QStringLiteral("ES"));
    if (has("\\bgerman\\b|deutsch|\\bger\\b") || AudioMode::spoken(name, QStringLiteral("DE"))) add(QStringLiteral("DE"));
    for (const char *l : { "PL", "TR" })
        if (AudioMode::spoken(name, QLatin1String(l))) add(QLatin1String(l));
    if (has("\\bitalian\\b|\\bita\\b")) add(QStringLiteral("IT"));
    if (has("\\bfrench\\b|\\bfra\\b|\\btruefrench\\b|\\bvostfr\\b|\\bvff\\b")) add(QStringLiteral("FR"));
    static const QRegularExpression cyrillicRe(QStringLiteral("[\\x{0400}-\\x{04FF}]"));
    if (has("\\brus(sian)?\\b|дубляж|русск") || name.contains(cyrillicRe)) add(QStringLiteral("RU"));
    if (has("\\bjapanese\\b|\\bjpn\\b|\\bjap\\b")) add(QStringLiteral("JA"));
    if (has("ukrain|\\bukr\\b")) add(QStringLiteral("UK"));
    if (has("\\bchinese\\b|\\bchs\\b|\\bcht\\b|\\bmandarin\\b")) add(QStringLiteral("ZH"));
    if (has("\\bkorean\\b|\\bkor\\b")) add(QStringLiteral("KO"));
    if (has("\\bhindi\\b|\\bhin\\b")) add(QStringLiteral("HI"));
    if (has("\\benglish\\b|\\beng\\b")) add(QStringLiteral("EN"));
    const bool multi = has("\\bmulti\\b|dual[ ._-]?(a|á)udio|dual[ ._-]?lat");
    if (multi && langs.isEmpty()) add(QStringLiteral("MULTI"));

    m["langs"] = langs;
    m["lang"] = langs.isEmpty() ? QString() : langs.first();
    m["dubbed"] = dubbed || multi;

    // Game builds: one search returns the same title a dozen times, and the only
    // thing separating the rows is the version. Without it the list is 51
    // indistinguishable lines.
    m["version"] = GameReleasePick::parseVersion(name);

    const QString contentLang = ContentLanguage::releaseTag();
    // Dub/sub/original relative to the user's language: the axis the segmented
    // filter acts on (a dubbed-hater and a dub-lover want opposite results).
    const AudioMode::Mode audio = AudioMode::classify(name, contentLang, langs, hints);
    m["native"] = langs.contains(contentLang) || audio == AudioMode::Dubbed;
    m["audioMode"] = AudioMode::key(audio);
    // in the user's language because it was made in it: not a dub, to the eye
    m["ownAudio"] = audio == AudioMode::Dubbed && hints.originalLang == contentLang;
}

void QmlSearchBridge::fillTrust(QVariantMap &m, const QString &name)
{
    ReleaseTrust::Release r;
    r.name = name;
    r.quality = m.value(QStringLiteral("quality")).toString();
    r.source = m.value(QStringLiteral("source")).toString();
    r.seeders = m.value(QStringLiteral("seedsN")).toInt();
    r.sizeBytes = m.value(QStringLiteral("sizeBytes")).toLongLong();

    // It never opened here: what the site says of its seeds is not believed.
    m["deadBefore"] = DeadReleases::contains(m.value(QStringLiteral("coverHash")).toString());

    const auto v = ReleaseTrust::assess(r);
    m["trust"] = ReleaseTrust::tierKey(v.tier);
    m["trustWhy"] = v.reasons.isEmpty() ? QString() : v.reasons.first();
    m["trustScore"] = v.score;
}

