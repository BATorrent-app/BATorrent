#include <catch2/catch_test_macros.hpp>
#include "services/metadata/gamereleasepick.h"

using GameReleasePick::Candidate;
using GameReleasePick::parseVersion;
using GameReleasePick::compareVersions;
using GameReleasePick::compareCandidates;
using GameReleasePick::best;

TEST_CASE("parseVersion reads v-prefixed and bare dotted builds", "[gamerelease]") {
    REQUIRE(parseVersion("Mecha Camilion v3.2.2 [Online-Fix]") == "3.2.2");
    REQUIRE(parseVersion("Mecha Camilion [Online-Fix] 2.4") == "2.4");
    REQUIRE(parseVersion("Game Title v1") == "1");
    REQUIRE(parseVersion("Something 2024 Repack") == "");   // year alone is not a version
    REQUIRE(parseVersion("FitGirl Repack") == "");
}

// Persona 5 Royal v1.3B was listed as "v1", older than any "v1.1".
TEST_CASE("a build's letter is part of its version", "[gamerelease]") {
    CHECK(parseVersion("[PC][FitGirl] Persona 5 Royal v1.3B + Bonus OST MULTi10") == "1.3B");
    CHECK(parseVersion("The Witcher 3 Wild Hunt Remastered.(v.5.01c).(2015) [Decepticon] RePack") == "5.01c");
    CHECK(parseVersion("Fallout.New.Vegas.V1.4.0.525a.REPACK-KaOs") == "1.4.0.525a");
    CHECK(parseVersion("Stardew Valley v1.5.6H3") == "1.5.6H3");
    CHECK(parseVersion("Some Game 2.5GB") == "");
    CHECK(compareVersions("1.3B", "1.2") > 0);
    CHECK(compareVersions("1.3b", "1.3B") == 0);
    CHECK(compareVersions("1.3b", "1.3") > 0);
    CHECK(compareVersions("5.00b", "5.01c") < 0);
}

TEST_CASE("compareVersions treats empty as oldest", "[gamerelease]") {
    REQUIRE(compareVersions("3.2.2", "2.4") > 0);
    REQUIRE(compareVersions("2.4", "3.2.2") < 0);
    REQUIRE(compareVersions("2.10", "2.9") > 0);
    REQUIRE(compareVersions("", "1.0") < 0);
    REQUIRE(compareVersions("1.0", "") > 0);
    REQUIRE(compareVersions("", "") == 0);
}

TEST_CASE("catalog beats seeded indexer when versions equal/missing", "[gamerelease]") {
    Candidate catalog{true, "", "2026-07-20T00:00:00Z", 0, true};
    Candidate bitsearch{false, "", "", 50, true};
    REQUIRE(compareCandidates(catalog, bitsearch) > 0);
    REQUIRE(best({bitsearch, catalog}) == 1);
}

TEST_CASE("what is far too small is not the game, nor the pick", "[gamerelease]") {
    const qint64 GB = 1024LL * 1024 * 1024;
    CHECK(GameReleasePick::sizeFloor({ 70 * GB, 150000, 60 * GB, 0 }) == 60 * GB / 50);
    CHECK(GameReleasePick::sizeFloor({ 70 * GB, 150000 }) == 0);     // two do not say which is right
    Candidate crack{false, "9.0", "", 900, true, true, 150000};
    Candidate a{false, "1.0", "", 10, true, true, 70 * GB}, b{false, "1.1", "", 5, true, true, 60 * GB};
    CHECK(best({crack, a, b}) == 2);
}

// The Witcher 3's Game of the Year page: 47 of its 59 releases were under 100 MB,
// thousands of seeds each and nobody on their trackers. One was the best pick.
TEST_CASE("fakes that are most of the list do not set its size", "[gamerelease]") {
    const qint64 MB = 1024 * 1024, GB = 1024 * MB;
    QList<Candidate> all;
    for (int i = 0; i < 47; ++i) all << Candidate{false, "1.32", "", 6000 - i, true, true, (i % 2 ? 39 : 22) * MB};
    for (int i = 0; i < 12; ++i) all << Candidate{false, "", "", 40 - i, true, i == 0, (33 + i) * GB};
    CHECK(best(all) == 47);
    // a small game is not hidden by one collection that names it
    CHECK(GameReleasePick::sizeFloor({ 363 * MB, 418 * MB, 602 * MB, 667 * MB, 90 * GB }) < 100 * MB);
}

TEST_CASE("a soundtrack or a console copy is not the game", "[gamerelease]") {
    using GameReleasePick::otherThing;
    CHECK(otherThing("Persona 5 The Royal Soundtrack", false) == "extra");
    CHECK(otherThing("Crimson Desert Soundtrack Collection [FLAC]", false) == "extra");
    CHECK(otherThing("Persona 5 Royal Art Book.zip", false) == "extra");
    CHECK(otherThing("Persona 5 Royal [NSP]", false) == "console");
    CHECK(otherThing("Persona 5 Royal [SWITCH]", false) == "console");
    CHECK(otherThing("Stardew Valley (USA, Europe) (En,Ja,Fr,De,Es,It)", false) == "console");
    CHECK(otherThing("Fallout.New.Vegas.XBOX360-MARVEL", false) == "console");
    // the game, with something added or a word in common
    CHECK(otherThing("[PC][FitGirl] Persona 5 Royal v1.3B + Bonus OST MULTi10", true) == "");
    CHECK(otherThing("Hollow Knight: Silksong & Soundtrack Bundle, v1.1.33339 + Bonus OST [FitGirl Repack]", true) == "");
    CHECK(otherThing("Persona 5 Royal - v1.0.0 + Switch Emulators [FitGirl Repack]", true) == "");
    CHECK(otherThing("Persona 5 Royal by Igruha", true) == "");

    Candidate disc{false, "9.0", "", 900, true, true, 0, true}, game{false, "", "", 1, true, false};
    CHECK(best({disc, game}) == 1);
    CHECK(best({disc}) == -1);
}

TEST_CASE("newer version wins even from indexer", "[gamerelease]") {
    Candidate catalog{true, "2.4", "2024-01-01T00:00:00Z", 0, true};
    Candidate bitsearch{false, "3.2.2", "", 3, true};
    REQUIRE(compareCandidates(bitsearch, catalog) > 0);
    REQUIRE(best({catalog, bitsearch}) == 1);
}

TEST_CASE("fresher catalog version beats stale BitSearch", "[gamerelease]") {
    // The Mecha Camilion case: Online-Fix catalog at 3.2.2 vs BitSearch at 2.4.
    Candidate catalog{true, "3.2.2", "2026-07-01T00:00:00Z", 0, true};
    Candidate bitsearch{false, "2.4", "", 12, true};
    REQUIRE(best({bitsearch, catalog}) == 1);
    REQUIRE(compareCandidates(catalog, bitsearch) > 0);
}

TEST_CASE("rows without a URI are never chosen", "[gamerelease]") {
    Candidate dead{true, "9.9.9", "2026-01-01T00:00:00Z", 0, false};
    Candidate live{false, "1.0", "", 5, true};
    REQUIRE(best({dead, live}) == 1);
    REQUIRE(best({dead}) == -1);
}

TEST_CASE("empty candidate list returns -1", "[gamerelease]") {
    REQUIRE(best({}) == -1);
}

TEST_CASE("higher seeders break ties when version and catalog equal", "[gamerelease]") {
    Candidate a{false, "1.0", "", 3, true};
    Candidate b{false, "1.0", "", 40, true};
    REQUIRE(compareCandidates(b, a) > 0);
    REQUIRE(best({a, b}) == 1);
}

TEST_CASE("newer uploadDate breaks catalog ties at same version", "[gamerelease]") {
    Candidate older{true, "2.0", "2024-01-01T00:00:00Z", 0, true};
    Candidate newer{true, "2.0", "2026-06-01T00:00:00Z", 0, true};
    REQUIRE(compareCandidates(newer, older) > 0);
    REQUIRE(best({older, newer}) == 1);
}

TEST_CASE("Get & Install pick prefers catalog over sparse BitSearch swarm", "[gamerelease]") {
    // Characterization of the gwResolve → pickBestResult game path.
    Candidate catalog{true, "1.2.0", "2026-07-20T00:00:00Z", 0, true};
    Candidate sparse{false, "1.2.0", "", 1, true};
    Candidate deadHttp{true, "9.0.0", "2026-07-21T00:00:00Z", 0, false};
    REQUIRE(best({sparse, deadHttp, catalog}) == 2);
}

// The best pick for Silent Hill: Townfall went to an unknown upload with
// "v1.4.1" in its name and 6 seeds, over FitGirl, RUNE and KaOs releases.
TEST_CASE("a known group's release beats an unknown one with a version number", "[gamerelease]") {
    Candidate unknownWithVersion{false, "1.4.1", "", 6, true, false};
    Candidate fitgirl{false, "", "", 19, true, true};
    REQUIRE(GameReleasePick::compareCandidates(fitgirl, unknownWithVersion) > 0);
    // Between two known groups the version still decides.
    Candidate runeNew{false, "1.4.1", "", 7, true, true};
    REQUIRE(GameReleasePick::compareCandidates(runeNew, fitgirl) > 0);
    // And a link still beats everything.
    Candidate noLink{false, "", "", 99, false, true};
    REQUIRE(GameReleasePick::compareCandidates(unknownWithVersion, noLink) > 0);
}

// The Witcher 3's list led with files nobody had, on the word of a site that
// said thousands of seeds.
TEST_CASE("the pick has people sharing it, and prefers the group's own torrent", "[gamerelease]") {
    const auto game = [](const char *version, int live, bool official) {
        Candidate c{ official, version, "", 0, true, true };
        c.live = live;
        c.official = official;
        return c;
    };
    const Candidate own = game("5.00b", 255, true), newer = game("5.01c", 20, false);
    CHECK(best({ newer, own }) == 1);
    CHECK(best({ game("5.02", 0, true), newer }) == 1);          // nobody shares it
    CHECK(best({ game("5.00b", 2, true), newer }) == 1);         // too few to count on
    CHECK(best({ game("5.00b", 2, true) }) == 0);                // but better than nothing
    CHECK(best({ game("5.00b", 0, true) }) == -1);
    Candidate listed = game("1.4", 46, true), onSite = game("1.4", 8, true);   // one post, two torrents
    listed.fromCatalog = false;
    listed.seeders = 46;
    onSite.seeders = 8;
    CHECK(best({ onSite, listed }) == 1);
    CHECK(GameReleasePick::parseVersion("Game of the Year Edition v1.31/v1.32 + HD Mod") == "1.31");
    CHECK(best({ newer, game("5.00b", -1, true) }) == 1);        // trackers silent: judged by the rest
    Candidate another = game("9.0", 900, true);
    another.otherName = true;
    CHECK(best({ another, newer }) == 1);
}

TEST_CASE("a release that names another game is told apart", "[gamerelease]") {
    using GameReleasePick::namesAnother;
    const QStringList knight{ "hollow", "knight" }, vegas{ "fallout", "new", "vegas" }, witcher{ "witcher", "wild", "hunt", "3" };
    CHECK(namesAnother("Hollow Knight: Silksong, v1.1.33339 + Bonus OST [FitGirl Repack]", knight));
    CHECK(namesAnother("Fallout 3 + Fallout New Vegas [KaOs Repack]", vegas));
    CHECK(namesAnother("Tale of Two Wastelands Fallout New Vegas", vegas));
    CHECK_FALSE(namesAnother("Hollow.Knight.v1.5.78-GOG", knight));
    CHECK_FALSE(namesAnother("Fallout: New Vegas \u2013 Ultimate Edition \u2013 v1.4.0.525 GOG", vegas));
    CHECK_FALSE(namesAnother("The Witcher 3: Wild Hunt \u2013 Remastered, v5.00b (Steam/GOG) + All DLCs", witcher));
    CHECK_FALSE(namesAnother("[DL] The Witcher 3 Wild Hunt GOTY [P] [RUS]", witcher));
    CHECK_FALSE(namesAnother("Metaphor: ReFantazio \u2013 Atlus 35th Digital Anniversary Edition, v1.0.13.0", { "metaphor", "refantazio" }));
}
