// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/discovery/addonparse.h"

#include "services/platform/contentlanguage.h"
#include "services/platform/utils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QXmlStreamReader>

namespace {

// Nyaa closed its JSON search; its RSS one carries the same fields, as
// <nyaa:infoHash>, <nyaa:seeders>, <nyaa:size>...
QList<TorrentSearchResult> parseRssItems(const SearchProvider &p, const QByteArray &data)
{
    QList<TorrentSearchResult> results;
    const QString trackerParams = AddonParse::magnetTrackerParams();
    QXmlStreamReader xml(data);
    TorrentSearchResult r;
    bool inItem = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QString tag = xml.name().toString();
            if (tag == QLatin1String("item")) { r = {}; inItem = true; continue; }
            if (!inItem) continue;
            if (tag == QLatin1String("title")) r.name = xml.readElementText().trimmed();
            else if (tag == QLatin1String("infoHash")) r.infoHash = xml.readElementText().trimmed();
            else if (tag == QLatin1String("seeders")) r.seeders = xml.readElementText().toInt();
            else if (tag == QLatin1String("leechers")) r.leechers = xml.readElementText().toInt();
            else if (tag == QLatin1String("size")) r.size = AddonParse::parseSizeValue(xml.readElementText());
        } else if (xml.isEndElement() && xml.name() == QLatin1String("item")) {
            inItem = false;
            if (!AddonParse::isValidInfoHash(r.infoHash)) continue;
            r.provider = p.name;
            r.magnet = QStringLiteral("magnet:?xt=urn:btih:%1&dn=%2%3")
                .arg(r.infoHash, QUrl::toPercentEncoding(r.name), trackerParams);
            results.append(r);
        }
    }
    return results;
}

}

namespace AddonParse {

int retryDelayMs(int httpStatus, const QByteArray &retryAfter, int attempt)
{
    if (httpStatus == 0) return 800 * attempt;            // no answer: a dropped or timed out connection
    if (httpStatus >= 500) return 1500 * attempt;
    // A server that says "in 3 seconds" gets asked again; a spent daily quota does not.
    const int wait = retryAfter.trimmed().toInt();
    if (httpStatus == 429 && wait >= 1 && wait <= 10) return wait * 1000;
    return -1;
}

bool isValidInfoHash(const QString &h)
{
    static const QRegularExpression re(
        QStringLiteral("^([0-9A-Fa-f]{40}|[0-9A-Fa-f]{64}|[A-Za-z2-7]{32})$"));
    // all zeros is how apibay fills its "No results returned" row
    static const QRegularExpression zeros(QStringLiteral("^0+$"));
    return re.match(h).hasMatch() && !zeros.match(h).hasMatch();
}

QString normalizeAddonBaseUrl(QString url)
{
    url = url.trimmed();
    // an "Install" button's link: the same address under Stremio's own scheme
    static const QString stremio = QStringLiteral("stremio://");
    if (url.startsWith(stremio, Qt::CaseInsensitive))
        url = QStringLiteral("https://") + url.mid(stremio.size());
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    for (const QString &page : { QStringLiteral("/manifest.json"), QStringLiteral("/configure") })
        if (url.endsWith(page, Qt::CaseInsensitive))
            url.chop(page.size());
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

bool isConfiguredLink(const QString &text, const QString &addonUrl)
{
    const QString link = text.trimmed();
    if (link.contains(QLatin1Char('\n')) || !link.endsWith(QLatin1String("/manifest.json"), Qt::CaseInsensitive))
        return false;
    const QString base = normalizeAddonBaseUrl(link);
    const QUrl url(base);
    return url.isValid() && url.host() == QUrl(addonUrl).host() && url.port() == QUrl(addonUrl).port()
        && base != normalizeAddonBaseUrl(addonUrl);
}

bool isConfigurable(const QByteArray &manifest)
{
    const QJsonObject hints = QJsonDocument::fromJson(manifest).object()
                                  .value(QStringLiteral("behaviorHints")).toObject();
    return hints.value(QStringLiteral("configurable")).toBool()
        || hints.value(QStringLiteral("configurationRequired")).toBool();
}

QStringList nonTorrentTexts(const QByteArray &data)
{
    QStringList out;
    for (const auto &val : QJsonDocument::fromJson(data).object().value(QStringLiteral("streams")).toArray()) {
        const QJsonObject s = val.toObject();
        if (isValidInfoHash(s.value(QStringLiteral("infoHash")).toString())
            || s.value(QStringLiteral("url")).toString().startsWith(QLatin1String("magnet:")))
            continue;
        QString text = s.value(QStringLiteral("title")).toString();
        if (text.isEmpty()) text = s.value(QStringLiteral("description")).toString();
        if (text.isEmpty()) text = s.value(QStringLiteral("name")).toString();
        out << decodeHtmlEntities(text);
    }
    return out;
}

QString streamBaseUrl(const QString &addonUrl, const QString &torrentioLang)
{
    if (!QUrl(addonUrl).host().contains(QLatin1String("torrentio"))) return addonUrl;
    if (addonUrl.contains(QLatin1Char('='))) return addonUrl;
    const QString sorted = addonUrl + QLatin1String("/sort=seeders");
    return torrentioLang.isEmpty() ? sorted : sorted + QLatin1String("|language=") + torrentioLang;
}

QString torrentioLanguageTag(Translator::Language lang)
{
    switch (lang) {
    case Translator::Portuguese: return QStringLiteral("portuguese");
    case Translator::Spanish:    return QStringLiteral("spanish");
    case Translator::Russian:    return QStringLiteral("russian");
    case Translator::Japanese:   return QStringLiteral("japanese");
    case Translator::Chinese:    return QStringLiteral("chinese");
    case Translator::German:     return QStringLiteral("german");
    case Translator::Ukrainian:  return QStringLiteral("ukrainian");
    case Translator::Turkish:    return QStringLiteral("turkish");
    case Translator::Polish:     return QStringLiteral("polish");
    case Translator::English:    break;
    }
    return {};
}

QString torrentioLanguageForApp()
{
    if (!QSettings().value(QStringLiteral("preferNativeLang"), true).toBool())
        return {};
    return torrentioLanguageTag(ContentLanguage::current());
}

QString magnetTrackerParams()
{
    static const QStringList trackers = {
        QStringLiteral("udp://tracker.opentrackr.org:1337/announce"),
        QStringLiteral("udp://open.stealth.si:80/announce"),
        QStringLiteral("udp://exodus.desync.com:6969/announce"),
        QStringLiteral("udp://open.demonii.com:1337/announce"),
        QStringLiteral("udp://tracker.torrent.eu.org:451/announce"),
        QStringLiteral("udp://explodie.org:6969/announce"),
    };
    QString params;
    for (const auto &t : trackers)
        params += QLatin1String("&tr=") + QUrl::toPercentEncoding(t);
    return params;
}

qint64 parseSizeValue(const QJsonValue &v)
{
    if (v.isDouble()) return static_cast<qint64>(v.toDouble());
    QString s = v.toString().trimmed();
    s.replace(QChar(0x00A0), QLatin1Char(' '));
    if (s.isEmpty()) return 0;
    bool ok = false;
    const qint64 plain = s.toLongLong(&ok);
    if (ok) return plain;
    static const QRegularExpression re(
        QStringLiteral("([\\d.,]+)\\s*([KMGT]?)i?B"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(s);
    if (!m.hasMatch()) return 0;
    const double num = m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    const QString u = m.captured(2).toUpper();
    const double mult = u == QLatin1String("K") ? 1024.0
                      : u == QLatin1String("M") ? 1024.0 * 1024
                      : u == QLatin1String("G") ? 1024.0 * 1024 * 1024
                      : u == QLatin1String("T") ? 1024.0 * 1024 * 1024 * 1024 : 1.0;
    return static_cast<qint64>(num * mult);
}

QList<TorrentSearchResult> parseProviderResponse(const SearchProvider &p, const QByteArray &data)
{
    if (data.trimmed().startsWith("<?xml") || data.trimmed().startsWith("<rss")) return parseRssItems(p, data);
    QJsonDocument doc = QJsonDocument::fromJson(data);

    QJsonArray arr;
    if (p.arrayPath.isEmpty()) {
        if (doc.isArray()) arr = doc.array();
    } else {
        QJsonObject root = doc.object();
        QJsonValue v = root.value(p.arrayPath);
        if (v.isArray()) arr = v.toArray();
    }

    const QString trackerParams = magnetTrackerParams();

    QList<TorrentSearchResult> results;
    for (const auto &val : arr) {
        QJsonObject obj = val.toObject();
        QString name = decodeHtmlEntities(obj.value(p.namePath).toString());
        QString infoHash = obj.value(p.hashPath).toString();
        if (!isValidInfoHash(infoHash)) continue;

        TorrentSearchResult r;
        r.name = name;
        r.infoHash = infoHash;
        r.size = parseSizeValue(obj.value(p.sizePath));
        r.seeders = obj.value(p.seedersPath).toVariant().toInt();
        r.leechers = obj.value(p.leechersPath).toVariant().toInt();
        r.category = obj.value(QStringLiteral("category")).toString();
        r.provider = p.name;
        // torrent-indexer lists the audio of what it reads off the Brazilian
        // sites, and links each one to its IMDb page.
        QStringList audio;
        for (const auto &a : obj.value(QStringLiteral("audio")).toArray()) audio << a.toString();
        r.languages = audio.join(QStringLiteral(", "));
        static const QRegularExpression imdbRe(QStringLiteral("tt\\d{5,}"));
        r.imdbId = imdbRe.match(obj.value(QStringLiteral("imdb")).toString()).captured(0);
        r.magnet = QStringLiteral("magnet:?xt=urn:btih:%1&dn=%2%3")
            .arg(infoHash, QUrl::toPercentEncoding(name), trackerParams);
        results.append(r);
    }
    return results;
}

bool parseManifestJson(const QByteArray &data, const QString &baseUrl, AddonManifest *out)
{
    if (!out) return false;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) return false;

    QJsonObject obj = doc.object();
    AddonManifest m;
    m.id = obj.value(QStringLiteral("id")).toString();
    m.name = obj.value(QStringLiteral("name")).toString(QStringLiteral("Unknown Addon"));
    m.description = obj.value(QStringLiteral("description")).toString();
    m.url = baseUrl;

    for (const auto &t : obj.value(QStringLiteral("types")).toArray())
        m.types.append(t.toString());

    for (const auto &r : obj.value(QStringLiteral("resources")).toArray()) {
        if (r.isString())
            m.resources.append(r.toString());
        else if (r.isObject())
            m.resources.append(r.toObject().value(QStringLiteral("name")).toString());
    }

    m.enabled = true;
    *out = m;
    return true;
}

QList<CatalogItem> parseCatalogMetas(const QByteArray &data)
{
    QList<CatalogItem> items;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    for (const auto &val : doc.object().value(QStringLiteral("metas")).toArray()) {
        QJsonObject m = val.toObject();
        CatalogItem item;
        item.id = m.value(QStringLiteral("id")).toString();
        item.type = m.value(QStringLiteral("type")).toString();
        item.name = decodeHtmlEntities(m.value(QStringLiteral("name")).toString());
        item.poster = m.value(QStringLiteral("poster")).toString();
        const QString release = m.value(QStringLiteral("releaseInfo")).toString();
        if (!release.isEmpty())
            item.year = release.left(4).toInt();
        if (!item.id.isEmpty())
            items.append(item);
    }
    return items;
}

void readStreamTitle(StreamResult &r)
{
    // Torrentio writes the torrent name, then the file when the torrent holds
    // more than one, then "👤 561 💾 1.29 GB ⚙️ Nyaa", then language flags.
    static const QString seedMark = QString::fromUtf8("\xF0\x9F\x91\xA4");   // 👤
    static const QString sizeMark = QString::fromUtf8("\xF0\x9F\x92\xBE");   // 💾
    static const QString siteMark = QString::fromUtf8("\xE2\x9A\x99");       // ⚙ (the FE0F after it is optional)
    QStringList names, after;
    bool pastStats = false;
    for (const QString &raw : r.title.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        if (pastStats) { after << line; continue; }
        if (line.contains(seedMark) || line.contains(sizeMark) || line.contains(siteMark)) {
            static const QRegularExpression seedRe(seedMark + QStringLiteral("\\s*(\\d+)"));
            static const QRegularExpression sizeRe(sizeMark + QStringLiteral("\\s*([\\d.,]+\\s*[KMGT]?i?B)"),
                                                   QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression siteRe(siteMark + QStringLiteral("\\x{FE0F}?\\s*(\\S+)"));
            const auto seeds = seedRe.match(line);
            if (seeds.hasMatch()) r.seeders = seeds.captured(1).toInt();
            const auto size = sizeRe.match(line);
            if (size.hasMatch() && r.size <= 0) r.size = parseSizeValue(size.captured(1));
            const auto site = siteRe.match(line);
            if (site.hasMatch()) r.source = site.captured(1);
            pastStats = true;
            continue;
        }
        names << line;
    }
    r.languages = after.join(QLatin1Char('\n'));
    r.torrentName = names.value(0);
    const QString fileLine = names.value(1);
    if (r.fileName.isEmpty()) r.fileName = fileLine;
    const auto stem = [](QString s) {
        s = s.section(QLatin1Char('/'), -1);
        const int dot = s.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && s.size() - dot <= 5) s.truncate(dot);
        return s.trimmed();
    };
    // "Show.S01E03.720p.WEB.x264" is a name with no extension, ".x264" and all
    const QString file = stem(r.fileName);
    r.inPack = !fileLine.isEmpty()
            || (!file.isEmpty() && !r.torrentName.isEmpty()
                && file.compare(r.torrentName, Qt::CaseInsensitive) != 0
                && file.compare(stem(r.torrentName), Qt::CaseInsensitive) != 0);
}

QList<StreamResult> parseStreamResults(const QByteArray &data, const QString &addonName)
{
    QList<StreamResult> out;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    for (const auto &val : doc.object().value(QStringLiteral("streams")).toArray()) {
        QJsonObject s = val.toObject();
        StreamResult r;
        r.addonName = addonName;

        const QString infoHash = s.value(QStringLiteral("infoHash")).toString();
        if (isValidInfoHash(infoHash)) {
            r.magnet = QStringLiteral("magnet:?xt=urn:btih:%1").arg(infoHash);
            for (const auto &src : s.value(QStringLiteral("sources")).toArray()) {
                const QString tracker = src.toString();
                if (tracker.startsWith(QLatin1String("tracker:")))
                    r.magnet += QLatin1String("&tr=") + QUrl::toPercentEncoding(tracker.mid(8));
            }
        } else {
            r.magnet = s.value(QStringLiteral("url")).toString();
        }

        r.title = decodeHtmlEntities(s.value(QStringLiteral("title")).toString());
        if (r.title.isEmpty())   // newer addons moved the text to "description"
            r.title = decodeHtmlEntities(s.value(QStringLiteral("description")).toString());
        if (r.title.isEmpty())
            r.title = decodeHtmlEntities(s.value(QStringLiteral("name")).toString());

        r.label = decodeHtmlEntities(s.value(QStringLiteral("name")).toString());
        const QJsonObject hints = s.value(QStringLiteral("behaviorHints")).toObject();
        r.size = hints.value(QStringLiteral("videoSize")).toVariant().toLongLong();
        r.fileIdx = s.contains(QStringLiteral("fileIdx")) ? s.value(QStringLiteral("fileIdx")).toInt(-1) : -1;
        r.fileName = hints.value(QStringLiteral("filename")).toString();
        readStreamTitle(r);

        if (!r.magnet.isEmpty() && r.magnet.startsWith(QLatin1String("magnet:")))
            out.append(r);
    }
    return out;
}

QList<TorrentSearchResult> parseApibayArray(const QByteArray &data, const QString &providerName)
{
    QList<TorrentSearchResult> results;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isArray()) return results;

    const QString trackerParams = magnetTrackerParams();
    for (const auto &val : doc.array()) {
        QJsonObject obj = val.toObject();
        QString name = decodeHtmlEntities(obj.value(QStringLiteral("name")).toString());
        QString infoHash = obj.value(QStringLiteral("info_hash")).toString();
        if (!isValidInfoHash(infoHash))
            continue;

        TorrentSearchResult r;
        r.name = name;
        r.infoHash = infoHash;
        r.size = obj.value(QStringLiteral("size")).toVariant().toLongLong();
        r.seeders = obj.value(QStringLiteral("seeders")).toVariant().toInt();
        r.leechers = obj.value(QStringLiteral("leechers")).toVariant().toInt();
        r.category = obj.value(QStringLiteral("category")).toString();
        r.provider = providerName;
        r.magnet = QStringLiteral("magnet:?xt=urn:btih:%1&dn=%2%3")
            .arg(infoHash, QUrl::toPercentEncoding(name), trackerParams);
        results.append(r);
    }
    return results;
}

} // namespace AddonParse
