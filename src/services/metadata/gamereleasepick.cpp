// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/metadata/gamereleasepick.h"

#include <QRegularExpression>
#include <algorithm>

namespace GameReleasePick {

QString parseVersion(const QString &title)
{
    // Group 1 = "v1.2.3"; group 2 = bare "3.2.2" (needs a dot so years aren't versions).
    static const QRegularExpression re(
        QStringLiteral(
            "(?:^|[.\\s\\-_\\[\\(])"
            "(?:v(\\d+(?:\\.\\d+){0,3}(?:[a-z]\\d{0,2})?)|(\\d+\\.\\d+(?:\\.\\d+){0,2}(?:[a-z]\\d{0,2})?))"
            "(?=[.\\s\\-_\\]\\)]|$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(title);
    if (!m.hasMatch())
        return {};
    const QString tagged = m.captured(1);
    return tagged.isEmpty() ? m.captured(2) : tagged;
}

namespace {

// "3B" is build 3, letter "b".
int buildNumber(const QString &part, QString *letter)
{
    int n = 0;
    while (n < part.size() && part.at(n).isDigit()) ++n;
    *letter = part.mid(n).toLower();
    return part.left(n).toInt();
}

}

QString otherThing(const QString &title, bool knownGroup)
{
    // What comes after a "+" or a "bonus" is in the box with the game.
    static const QRegularExpression withIt(QStringLiteral("[+&]|\\b(?:bonus|incl|with)\\b"),
                                           QRegularExpression::CaseInsensitiveOption);
    const qsizetype cut = title.indexOf(withIt);
    const QString head = cut > 0 ? title.left(cut) : title;

    static const QRegularExpression pc(QStringLiteral("\\b(?:PC|Windows)\\b"), QRegularExpression::CaseInsensitiveOption);
    // The last form is how console dumps are catalogued: "(USA, Europe) (En,Fr,De)".
    static const QRegularExpression console(
        QStringLiteral("\\b(?:NSP|NSZ|XCI|PS[2-5]|PSVita|Xbox ?(?:360|One)|X360|Wii ?U?)\\b"
                       "|[\\[(](?:360|(?:Nintendo )?Switch)[\\])]"
                       "|\\((?:World|USA|Europe|Japan)[^)]*\\) \\((?:En|Ja)(?:,[^)]*)?\\)"),
        QRegularExpression::CaseInsensitiveOption);
    if (head.contains(console) && !head.contains(pc)) return QStringLiteral("console");

    static const QRegularExpression extra(
        QStringLiteral("\\b(?:soundtrack|OST|FLAC|MP3|art ?book|game guide)\\b"
                       "|\\x{30B5}\\x{30A6}\\x{30F3}\\x{30C9}\\x{30C8}\\x{30E9}\\x{30C3}\\x{30AF}"),
        QRegularExpression::CaseInsensitiveOption);
    if (!knownGroup && head.contains(extra)) return QStringLiteral("extra");
    return {};
}

int compareVersions(const QString &a, const QString &b)
{
    // Empty build = oldest. Same idea as Python: pad missing parts with 0.
    if (a.isEmpty() || b.isEmpty())
        return a.isEmpty() == b.isEmpty() ? 0 : (a.isEmpty() ? -1 : 1);

    const QStringList pa = a.split(QLatin1Char('.'));
    const QStringList pb = b.split(QLatin1Char('.'));
    for (int i = 0, n = qMax(pa.size(), pb.size()); i < n; ++i) {
        QString la, lb;
        const int va = buildNumber(pa.value(i), &la);
        const int vb = buildNumber(pb.value(i), &lb);
        if (va != vb)
            return va < vb ? -1 : 1;
        if (la != lb)
            return la < lb ? -1 : 1;
    }
    return 0;
}

int compareCandidates(const Candidate &a, const Candidate &b)
{
    if (a.hasUri != b.hasUri)
        return a.hasUri ? 1 : -1;

    if (a.notGame != b.notGame)
        return a.notGame ? -1 : 1;

    if (a.knownGroup != b.knownGroup)
        return a.knownGroup ? 1 : -1;

    // Newer build wins even if it came from a public indexer: catalog-first
    // must not hide a strictly fresher BitSearch hit.
    const int ver = compareVersions(a.version, b.version);
    if (ver != 0) return ver;

    if (a.fromCatalog != b.fromCatalog)
        return a.fromCatalog ? 1 : -1;

    if (a.uploadDate != b.uploadDate) {
        if (a.uploadDate.isEmpty()) return -1;
        if (b.uploadDate.isEmpty()) return 1;
        return a.uploadDate < b.uploadDate ? -1 : 1;
    }

    if (a.seeders != b.seeders)
        return a.seeders < b.seeders ? -1 : 1;
    return 0;
}

qint64 sizeFloor(QList<qint64> sizes)
{
    sizes.removeIf([](qint64 s) { return s <= 0; });
    if (sizes.size() < 3) return 0;
    std::sort(sizes.begin(), sizes.end());
    return sizes.at(qMax(sizes.size() / 2, sizes.size() - 3)) / 50;
}

int best(const QList<Candidate> &cands)
{
    QList<qint64> sizes;
    for (const Candidate &c : cands) sizes << c.sizeBytes;
    const qint64 floor = sizeFloor(sizes);
    int bestIdx = -1;
    for (int i = 0; i < cands.size(); ++i) {
        if (!cands[i].hasUri || cands[i].notGame) continue;
        if (cands[i].sizeBytes > 0 && cands[i].sizeBytes < floor) continue;
        if (bestIdx < 0 || compareCandidates(cands[i], cands[bestIdx]) > 0)
            bestIdx = i;
    }
    return bestIdx;
}

}
