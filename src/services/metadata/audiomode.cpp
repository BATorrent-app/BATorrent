// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/metadata/audiomode.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>

namespace {

struct Tokens { const char *dub; const char *sub; };

// "Eng.Fre.Ger.Ita", "EN/FR/DE": a code counts beside another one, since on
// its own "es", "tur" or "TR" is a word or a group's name.
#define BESIDE(codes) \
    "|\\b(eng|en|ita|it|spa|esp|es|fre|fra|fr|ger|deu|de|por|pt|rus|cze|hun|pol|pl|tur|tr|jpn|jap|chi|tha)" \
    "[./\\\\+-](" codes ")\\b" \
    "|\\b(" codes ")[./\\\\+-](eng|en|ita|it|spa|esp|es|fre|fra|fr|ger|deu|de|por|pt|rus|cze|hun|pol|pl|tur|tr|jpn|jap|chi|tha)\\b"

// Per-language scene/release vocabulary. `dub` = audio in that language;
// `sub` = original audio + subtitles in that language. Kept deliberately
// conservative: a false Dubbed is worse than a missed one (it hands an
// anti-dub viewer exactly what they filtered out).
const QHash<QString, Tokens> &tables()
{
    static const QHash<QString, Tokens> t = {
        // Not "dub": every one of 45 releases saying only that was dubbed in
        // Russian, English, Bengali... "Dual áudio" with its accent is a
        // Portuguese word; without it, it is anyone's (see classify).
        {"PT", {"dublad[oa]|dublagem|\\bnacional\\b|dual[ ._-]?áudio",
                "legendad[oa]|legenda|\\bleg\\b|leg[ ._-]?pt|vost[ ._-]?pt|sub[ ._-]?pt"}},
        {"ES", {"castellano|latino|doblad[oa]|espa[nñ]ol|\\bspanish\\b|\\besp\\b|\\bcast\\b"
                "|\\bdual[ ._-]*(lat|cast|esp|es\\b|yg)" BESIDE("spa|esp|es"),
                "subtitulad[oa]|subt[ií]tulos|\\bvose\\b|\\bsubs?[ ._-]?es(p|pa[nñ]ol)?\\b|\\b(spanish|esp)[ ._-]?subs?\\b"}},
        {"FR", {"truefrench|\\bvff\\b|\\bvf[fiq]?\\b|\\bfrench\\b|\\bfra\\b|multi",
                "vostfr|\\bvost\\b|sub[ ._-]?fr|st[ ._-]?fr"}},
        {"DE", {"\\bgerman\\b|deutsch|\\bger\\b|\\bdeu\\b|synchro" BESIDE("ger|deu|de"),
                "gersub|\\bger(man)?[ ._-]?sub|untertitel|\\bsub[ ._-]?de\\b|\\bsubs?\\b[^\\]\\n]*\\b(german|ger|deu)\\b"}},
        // "Lektor" is the Polish voice-over, and what most of its releases have.
        {"PL", {"\\blektor\\b|\\blector[ ._-]?pl\\b|\\bdub(bing|bed)?[ ._-]?pl|\\bpl[ ._-]?dub|\\bpolski\\b|\\bpolish\\b"
                "|\\b(19|20)\\d\\d[ ._()\\[\\]-]*pl\\b" BESIDE("pol|pl"),
                "\\bnapisy\\b|\\bpl[ ._-]?sub|\\bsubs?[ ._-]?pl\\b|\\bpolish[ ._-]?sub"}},
        // TURG and TURKO are groups that only release Turkish beside the original.
        {"TR", {"dublaj|\\btr[ ._-]?dub|türkçe|\\bturkce\\b|\\bturkish\\b|\\bturg\\b|\\bturko\\b" BESIDE("tur|tr"),
                "altyaz|\\btr[ ._-]?sub|\\bsubs?[ ._-]?tr\\b|\\bturkish[ ._-]?sub"}},
        {"IT", {"\\bita\\b|italian|\\bml\\b",
                "sub[ ._-]?ita|italian[ ._-]?sub"}},
        {"RU", {"дубляж|многоголос|\\brus\\b|\\brus(sian)?\\b|русск",
                "субтитр|sub[ ._-]?rus|rus[ ._-]?sub"}},
        {"UK", {"дубляж[ ._-]?укр|\\bukr\\b|ukrainian",
                "суб[а-я]*[ ._-]?укр|ukr[ ._-]?sub"}},
        {"ZH", {"国语|普通话|mandarin|cantonese",
                "中字|字幕|\\bchs\\b|\\bcht\\b|chi[ ._-]?sub"}},
        {"JA", {"\\bjpn?[ ._-]?dub\\b|japanese[ ._-]?dub",
                "\\bjp?[ ._-]?sub\\b|japanese[ ._-]?sub"}},
    };
    return t;
}

// The countries whose flag an addon uses for a language.
QStringList countries(const QString &lang)
{
    static const QHash<QString, QStringList> t = {
        {"PT", {"PT", "BR"}}, {"ES", {"ES", "MX"}}, {"FR", {"FR"}}, {"DE", {"DE"}}, {"IT", {"IT"}},
        {"RU", {"RU"}}, {"UK", {"UA"}}, {"ZH", {"CN", "TW"}}, {"JA", {"JP"}},
        {"PL", {"PL"}}, {"TR", {"TR"}},
    };
    return t.value(lang);
}

bool matches(const QString &name, const char *pattern)
{
    static QHash<const char *, QRegularExpression> cache;
    auto it = cache.find(pattern);
    if (it == cache.end())
        it = cache.insert(pattern, QRegularExpression(
            QString::fromUtf8(pattern), QRegularExpression::CaseInsensitiveOption
                                            | QRegularExpression::MultilineOption));
    return name.contains(*it);
}

// The country codes of the flags in a line ("🇬🇧 / 🇵🇹" → GB, PT).
QStringList flagsIn(const QString &line)
{
    QStringList out;
    QString code;
    for (const uint c : line.toUcs4()) {
        if (c < 0x1F1E6 || c > 0x1F1FF) { code.clear(); continue; }
        code += QChar(ushort('A' + (c - 0x1F1E6)));
        if (code.size() == 2) { out << code; code.clear(); }
    }
    return out;
}

enum FlagWord { NoFlags, OtherFlags, FlagsMaybe, FlagsSay };

// What an addon's flags say of the user's language. Torrentio writes "Dual
// Audio / 🇬🇧 / 🇵🇹"; the flags after "Multi Subs" are subtitles, and so are
// most of the long lists, and Portugal's flag on YTS's English films.
FlagWord flagWord(const QString &text, const QString &lang, const QString &site)
{
    const QStringList mine = countries(lang);
    FlagWord best = NoFlags;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const QStringList flags = flagsIn(line);
        if (flags.isEmpty() || matches(line, "multi(ple)?[ ._-]*sub")) continue;
        const bool has = std::any_of(flags.begin(), flags.end(), [&](const QString &f) { return mine.contains(f); });
        FlagWord w = NoFlags;
        if (!has) {
            const bool other = std::any_of(flags.begin(), flags.end(), [](const QString &f) {
                return f != QLatin1String("GB") && f != QLatin1String("US"); });
            w = other ? OtherFlags : NoFlags;
        } else if (matches(line, "dual[ ._-]?audio|\\bdubbed\\b")) {
            w = flags.size() <= 3 ? FlagsSay : FlagsMaybe;
        } else if (matches(line, "multi[ ._-]?audio")
                   || (flags.size() <= 3 && !matches(site, "\\byts\\b"))) {
            w = FlagsMaybe;
        }
        best = std::max(best, w);
    }
    return best;
}

// The name without what it says of its subtitles ("Napisy ENG-PL", "Subs:
// English, German", "Turkish Subs"): the languages left are the spoken ones.
QString withoutSubs(const QString &text)
{
    static const QString lang = QStringLiteral(
        "(?:english|eng|en|ingles|spanish|espa[nñ]ol|esp|spa|es|german|deutsch(?:e[nrs]?)?|ger|deu|de|turkish|türkçe|turkce|tur|tr"
        "|polish|polskie?|pol|pl|french|fre|fra|fr|italian|ita|it|russian|rus|portuguese|por|pt)");
    static const QString sub = QStringLiteral("(?:hard|multi)?(?:sub(?:s|bed|titles?|titulad[oa]s?|t[ií]tulos)?|untertiteln?|napisy|altyaz(?:[ıi](?:l[ıi])?)?)");
    // Said only after the word: "Castellano Subtitulado" may well be both.
    static const QString spoken = QStringLiteral("(?:%1|castellano|latino)").arg(lang);
    static const QRegularExpression before(
        QStringLiteral("\\b%1[ ._-]*%2(?![a-z])").arg(lang, sub), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression after(
        QStringLiteral("\\b(?:%2|vose)(?![a-z])[ ._:&,/\\\\+-]*(?:(?:al|auf)[ ._-]+)?(?:%1\\b[ ._:&,/\\\\+-]*)+").arg(spoken, sub),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression site(QStringLiteral("\\bwww\\.\\S+"), QRegularExpression::CaseInsensitiveOption);
    QString out = text;
    return out.replace(after, QStringLiteral(" ")).replace(before, QStringLiteral(" ")).replace(site, QStringLiteral(" "));
}

// The languages whose marks were checked against thousands of names; the
// others keep their plain word lists.
bool readsSpoken(const QString &lang)
{
    return lang == QLatin1String("DE") || lang == QLatin1String("ES")
        || lang == QLatin1String("PL") || lang == QLatin1String("TR");
}

const char *const kBrazilianSites = "bludv|comando(la|torrents|filmes)|wolverdon|mic[oã]?[ -]?le[aã]o"
                                    "|lapumia|vacatorrent|redetorrent|baixafilmes|torrentdosfilmes|ondebaixa";

}

namespace AudioMode {

bool spoken(const QString &releaseName, const QString &lang)
{
    const QString l = lang.toUpper();
    return readsSpoken(l) && matches(withoutSubs(releaseName), tables().value(l).dub);
}

QString squash(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower().normalized(QString::NormalizationForm_D))
        if (c.isLetterOrNumber()) out += c;
    return out;
}

bool hasAxis(const QString &userLang)
{
    return tables().contains(userLang.toUpper());
}

Mode classify(const QString &releaseName, const QString &userLang, const QStringList &namedLangs,
              const Hints &hints)
{
    const QString lang = userLang.toUpper();
    if (lang == QLatin1String("EN") || lang.isEmpty()) return Original;
    auto it = tables().constFind(lang);
    if (it == tables().constEnd()) return Original;
    // Named in other languages, not this one: its bare "Dual"/"Sub" is theirs.
    // English alone doesn't count, it is the original most releases carry.
    bool foreign = !namedLangs.contains(lang) && !namedLangs.contains(QLatin1String("MULTI"))
        && std::any_of(namedLangs.begin(), namedLangs.end(),
                       [](const QString &l) { return l != QLatin1String("EN"); });

    const bool pt = lang == QLatin1String("PT");
    const QString text = hints.more.isEmpty() ? releaseName : releaseName + QLatin1Char('\n') + hints.more;
    const bool sub = matches(text, it->sub);
    const FlagWord flags = flagWord(text, lang, hints.site);

    // Spanish shares titles with Portuguese, not the word "áudio" nor its sites.
    if (!pt && !namedLangs.contains(lang)
        && (matches(text, "dual[ ._-]?áudio|dublad[oa]") || matches(text, kBrazilianSites))) foreign = true;

    // Dub wins ties: a "Dual Áudio + Legendado" release still gives you the dub.
    if (!foreign && (readsSpoken(lang) ? spoken(text, lang) : matches(text, it->dub))) return Dubbed;

    // Made in the user's language: its own audio is the one they want. The flag
    // of "Tropa de Elite 2007 NL Subs" is the subtitles'.
    if (hints.originalLang == lang && !foreign && (flags != OtherFlags || matches(text, "subs?\\b"))) return Dubbed;

    // "PT-BR", "Portuguese", "Eng.Fre.Por.Spa": the language, without saying
    // what is in it. Audio, unless the same text talks about subtitles.
    const bool named = pt && matches(text, "\\bpt[ ._-]?br\\b|\\bportugu[eê]se?\\b|\\bbrazilian\\b"
                                           "|\\b(ita|eng|spa|fre|esp|jpn)[ ._/+-]+por\\b"
                                           "|\\bpor[ ._/+-]+(ita|eng|spa|fre|esp)\\b");
    const bool subsSaid = sub || matches(text, "\\bm?subs?\\b|multi(ple)?[ ._-]*sub|\\bleg(endas?)?\\b");
    if (named) return subsSaid ? Subbed : Dubbed;
    // "Dual Audio PT ITA": two languages, and the user's is one of the named
    if (namedLangs.contains(lang) && !subsSaid && matches(text, "dual[ ._-]?audio")) return Dubbed;

    // The Brazilian sites, by name or as the addon's source. They post dubs and
    // "legendado" releases, and only the second is always said.
    const bool dual = matches(text, "\\bdual\\b(?![ ._-]*(lat|yg|spa|cast|esp|ing)|[ ._-]*\\d+[ ._-]*sub)");
    // "Comando" counts only as a source: a film can be called that.
    if (pt && (matches(hints.site, "\\bcomando\\b")
               || matches(hints.site + QLatin1Char('\n') + text, kBrazilianSites))) {
        if (sub) return Subbed;
        if (dual || flags == FlagsSay || matches(hints.site, "mic[oã]?[ -]?le[aã]o")) return Dubbed;
        return Maybe;
    }
    if (flags == FlagsSay) return subsSaid ? Maybe : Dubbed;
    if (foreign) return Original;
    if (sub) return dual && pt ? Dubbed : Subbed;   // "DUAL ... Legendado": the other audio is ours
    if (flags == OtherFlags) return Original;
    if (flags == FlagsMaybe) return Maybe;

    if (hints.localTitle.size() > 4 && squash(text).contains(hints.localTitle))
        return dual ? Dubbed : Maybe;

    // A second language nobody names. Beside an English original that is often
    // the user's; beside a Japanese one it is English, unless it is written the
    // way Brazilian groups do ("DUAL.5.1").
    if (dual || matches(text, "dual[ ._-]?audio")) {
        const bool fromEnglish = hints.originalLang.isEmpty() || hints.originalLang == QLatin1String("EN");
        if (fromEnglish || (pt && matches(text, "\\bdual[ ._-]+[257][ .][01]\\b"))) return Maybe;
    }
    return Original;
}

QString key(Mode m)
{
    switch (m) {
    case Dubbed:  return QStringLiteral("dub");
    case Maybe:   return QStringLiteral("maybe");
    case Subbed:  return QStringLiteral("sub");
    case Original: break;
    }
    return QStringLiteral("original");
}

}
