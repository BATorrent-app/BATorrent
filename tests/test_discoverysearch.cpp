#include <catch2/catch_test_macros.hpp>
#include "services/discovery/discoverysearch.h"

#include <QVariantMap>

static QVariantMap work(const QString &title, const QString &type,
                        double rating = 0.0, const QString &year = {})
{
    QVariantMap m;
    m.insert(QStringLiteral("title"), title);
    m.insert(QStringLiteral("type"), type);
    m.insert(QStringLiteral("rating"), rating);
    m.insert(QStringLiteral("year"), year);
    return m;
}

TEST_CASE("rankAndMerge prefers exact name match then prefix", "[discoverysearch]") {
    QVariantList works{
        work(QStringLiteral("The Witcher 3"), QStringLiteral("game"), 9.5),
        work(QStringLiteral("Witcher Tales"), QStringLiteral("movie"), 6.0),
        work(QStringLiteral("The Witcher"), QStringLiteral("series"), 8.5),
        work(QStringLiteral("Unrelated"), QStringLiteral("movie"), 9.0),
    };
    const auto out = DiscoverySearch::rankAndMerge(QStringLiteral("The Witcher"), works);
    REQUIRE(out.size() == 4);
    REQUIRE(out[0].toMap().value(QStringLiteral("title")).toString()
            == QStringLiteral("The Witcher"));
    REQUIRE(out[0].toMap().value(QStringLiteral("type")).toString()
            == QStringLiteral("series"));
}

TEST_CASE("rankAndMerge rating tiebreak when scores match", "[discoverysearch]") {
    QVariantList works{
        work(QStringLiteral("Dune"), QStringLiteral("movie"), 8.0),
        work(QStringLiteral("Dune"), QStringLiteral("game"), 9.2),
    };
    const auto out = DiscoverySearch::rankAndMerge(QStringLiteral("Dune"), works);
    REQUIRE(out.size() == 2);
    REQUIRE(out[0].toMap().value(QStringLiteral("type")).toString()
            == QStringLiteral("game"));
    REQUIRE(out[0].toMap().value(QStringLiteral("rating")).toDouble() == 9.2);
}

TEST_CASE("rankAndMerge dedupes title|year|type", "[discoverysearch]") {
    QVariantList works{
        work(QStringLiteral("Alpha"), QStringLiteral("movie"), 7.0, QStringLiteral("2020")),
        work(QStringLiteral("Alpha"), QStringLiteral("movie"), 8.0, QStringLiteral("2020")),
        work(QStringLiteral("Alpha"), QStringLiteral("series"), 7.0, QStringLiteral("2020")),
    };
    const auto out = DiscoverySearch::rankAndMerge(QStringLiteral("Alpha"), works);
    REQUIRE(out.size() == 2);
}

static QVariantMap known(QVariantMap m, double n) { m.insert(QStringLiteral("known"), n); return m; }

static QStringList titlesOf(const QString &query, const QVariantList &works)
{
    QStringList out;
    for (const QVariant &v : DiscoverySearch::rankAndMerge(query, works))
        out << v.toMap().value(QStringLiteral("title")).toString() + QLatin1Char(' ')
                   + v.toMap().value(QStringLiteral("year")).toString();
    return out;
}

// "batman" led with the 2022 film and then three handheld games of 1989 and
// 1990 nobody rated, for being called just that; The Dark Knight was far below.
TEST_CASE("a namesake nobody knows does not pass the titles people know", "[discoverysearch]") {
    const QVariantList works{
        work("Batman", "game", 0, "1990"),
        known(work("Batman Begins", "movie", 7.7, "2005"), 21000),
        known(work("Batman", "movie", 7.2, "1989"), 8000),
        known(work("Batman", "movie", 7.7, "2022"), 11000),
        known(work("Batman: The Dark Knight", "movie", 8.5, "2008"), 34000),
    };
    CHECK(titlesOf("batman", works) == QStringList({ "Batman 2022", "Batman 1989",
          "Batman: The Dark Knight 2008", "Batman Begins 2005", "Batman 1990" }));
}

// The exact name still leads among titles people know, famous sequel or not.
TEST_CASE("the exact name leads among known titles", "[discoverysearch]") {
    CHECK(titlesOf("monster", { known(work("Monsters, Inc.", "movie", 7.8, "2001"), 18000),
                                known(work("Monster", "movie", 7.0, "2003"), 2000) }).first() == "Monster 2003");
    // by its original name, and past "the", accents and punctuation
    QVariantMap up = known(work("Up - Altas Aventuras", "movie", 8.0, "2009"), 2000);
    up.insert("originalTitle", "Up");
    CHECK(titlesOf("up", { known(work("Step Up", "movie", 6.7, "2006"), 30000), up }).first() == "Up - Altas Aventuras 2009");
    CHECK(titlesOf("spider man", { known(work("Spider-Man 2", "movie", 7.3, "2004"), 15000),
                                   known(work("Spider-Man", "movie", 7.3, "2002"), 9000) }).first() == "Spider-Man 2002");
    CHECK(titlesOf("pokemon", { known(work("Pokemon Heroes", "movie", 7, "2002"), 900),
                                known(work(QString::fromUtf8("Pok\xc3\xa9mon"), "series", 8, "1997"), 300) }).first().endsWith("1997"));
}
