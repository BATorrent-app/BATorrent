// SPDX-License-Identifier: MIT
// NameParser regression suite (Catch2 v3).
//
// Locks in the title parsing that drives cover-art lookup: release-site prefix
// stripping, episode (SxxExx / NxNN) detection with the show title taken from
// before the marker, movie year extraction, and game repacker detection.

#include <catch2/catch_test_macros.hpp>

#include "services/metadata/nameparser.h"

static ParsedName P(const char *s) { return NameParser::parse(QString::fromUtf8(s)); }

TEST_CASE("leading release-site prefixes are stripped", "[nameparser]")
{
    CHECK(P("www.UIndex.org - Euphoria US S03E08 in God We trust").cleanTitle == "Euphoria Us");
    CHECK(P("[ www.Torrenting.com ] - The Last of Us S01E05 1080p WEB-DL x265").cleanTitle == "The Last Of Us");
    CHECK(P("www.1337x.to - Breaking Bad S05E14 Ozymandias 720p").cleanTitle == "Breaking Bad");
    CHECK(P("[www.site.org]The.Bear.S02E03").cleanTitle == "The Bear");
    CHECK(P("www.sitedotorrent.com - euphoria s3e7").cleanTitle == "Euphoria");
}

TEST_CASE("a bare domain-looking name is not eaten (no trailing separator)", "[nameparser]")
{
    // "Doom.com" has no separator after the TLD, so it must NOT be treated as a
    // site prefix and stripped to nothing.
    CHECK_FALSE(P("Doom.com").cleanTitle.isEmpty());
}

TEST_CASE("episodes: season/episode parsed, title is the part before the marker", "[nameparser]")
{
    auto e = P("www.UIndex.org - Euphoria US S03E08 in God We trust");
    CHECK(e.contentType == ContentType::Series);
    CHECK(e.season == 3);
    CHECK(e.episode == 8);

    auto x = P("The Mandalorian 2x05 1080p");      // NxNN form
    CHECK(x.contentType == ContentType::Series);
    CHECK(x.season == 2);
    CHECK(x.episode == 5);
    CHECK(x.cleanTitle == "The Mandalorian");
}

TEST_CASE("movies: year extracted, no season", "[nameparser]")
{
    auto d = P("Dune.Part.Two.2024.2160p.UHD.BluRay");
    CHECK(d.cleanTitle == "Dune Part Two");
    CHECK(d.year == 2024);
    CHECK(d.season == -1);
    CHECK(d.episode == -1);
    CHECK(d.contentType == ContentType::Movie);
}

TEST_CASE("games: repacker tag detected", "[nameparser]")
{
    auto g = P("FitGirl - Cyberpunk 2077 v2.1");
    CHECK(g.cleanTitle == "Cyberpunk 2077");
    CHECK(g.contentType == ContentType::Game);
    CHECK(g.repackerTag == "FitGirl");
}

TEST_CASE("games: an OnlineFix archive name reads as a game", "[nameparser]")
{
    // The torrent is only this .rar; its name is the one game signal there is.
    auto a = P("BOMBANANA!.v1.0.0-OFME");
    CHECK(a.contentType == ContentType::Game);
    CHECK(a.repackerTag == "OFME");
    CHECK(P("Sons.Of.The.Forest.Build.21012025-OFME").contentType == ContentType::Game);
    CHECK(P("Restaurats.v0.19.1.16-OFME.part1").contentType == ContentType::Game);
}

TEST_CASE("roman numerals stay upper-case", "[nameparser]")
{
    CHECK(P("Final Fantasy VII Remake").cleanTitle == "Final Fantasy VII Remake");
}

TEST_CASE("audio channel layouts don't leak into the title", "[nameparser]")
{
    CHECK(P("The.Batman.2022.2160p.WEB-DL.DDP5.1.Atmos.DV.HDR.H.265-FLUX").cleanTitle == "The Batman");
    CHECK(P("Shogun.2024.S01E01.MULTi.1080p.WEB.H264-FW").cleanTitle == "Shogun");
}

TEST_CASE("Portuguese (BR) release tags are stripped from the title", "[nameparser]")
{
    CHECK(P("007 - Cassino Royale Dublado").cleanTitle == "007 - Cassino Royale");
    CHECK(P("Duna.Parte.2.2024.1080p.Legendado").cleanTitle == "Duna Parte 2");
    CHECK(P("Oppenheimer 2023 Dual.Áudio 1080p").cleanTitle == "Oppenheimer");
}

TEST_CASE("a Brazilian audio tag at the end of the title is not part of it", "[nameparser]")
{
    // The real name: "-Dub" stayed in ("Homem-aranha Um Novo Dia-dub"), TMDB
    // found nothing, and the lookup tried IGDB first.
    auto s = P("Homem-Aranha Um Novo Dia-Dub-2026");
    CHECK(s.cleanTitle.toLower() == "homem-aranha um novo dia");
    CHECK(s.year == 2026);
    CHECK(s.contentType == ContentType::Movie);
    CHECK(P("Duna Parte 2 Leg 2024").cleanTitle == "Duna Parte 2");
    CHECK(P("Tropa de Elite Nacional").cleanTitle == "Tropa De Elite");
    // Mid-title the same words stay: only the tail is a tag.
    CHECK(P("Dub Club 2010").cleanTitle == "Dub Club");
    CHECK(P("Spider-Man 2002").cleanTitle == "Spider-man");
}

TEST_CASE("anime fansub naming: [Group] Title - NN is an episode", "[nameparser]")
{
    auto f = P("[SubsPlease] Sousou no Frieren - 28 (1080p) [9C4F2E3A].mkv");
    CHECK(f.cleanTitle == "Sousou No Frieren");
    CHECK(f.contentType == ContentType::Series);
    CHECK(f.episode == 28);

    auto o = P("[HorribleSubs] One Piece - 1085 [720p].mkv");
    CHECK(o.cleanTitle == "One Piece");
    CHECK(o.episode == 1085);

    // An album "Artist - NN" without a leading [group] must NOT become an episode.
    auto a = P("Adele - 30 (2021) [FLAC]");
    CHECK(a.contentType != ContentType::Series);
    CHECK(a.episode == -1);
}

TEST_CASE("type scoring: game tokens win over a stray video tag", "[nameparser]")
{
    // No repacker group, but a Denuvo marker → still a game.
    CHECK(P("Hogwarts Legacy Denuvo Bypass").contentType == ContentType::Game);
    CHECK(P("Elden Ring [Goldberg]").contentType == ContentType::Game);
    // A movie REPACK release must stay a movie (REPACK is ambiguous, not a game token).
    CHECK(P("Dune Part Two 2024 1080p REPACK x264").contentType == ContentType::Movie);
}

TEST_CASE("edition/release qualifiers are stripped from the title", "[nameparser]")
{
    CHECK(P("Hades II Early Access").cleanTitle == "Hades II");
    CHECK(P("The Witcher 3 Wild Hunt Complete Edition").cleanTitle == "The Witcher 3 Wild Hunt");
    CHECK(P("Hogwarts Legacy Deluxe Edition").cleanTitle == "Hogwarts Legacy");
    CHECK(P("Cyberpunk 2077 Ultimate Edition").cleanTitle == "Cyberpunk 2077");
    CHECK(P("Skyrim Special Edition").cleanTitle == "Skyrim");
}

TEST_CASE("a lone [Repack] tag doesn't misclassify a game as a movie", "[nameparser]")
{
    // No resolution/codec/year: "Repack" alone must not score video.
    CHECK(P("Red Dead Redemption 2 [Repack]").contentType != ContentType::Movie);
    // A real movie repack still has resolution+codec, so it stays a movie.
    CHECK(P("Dune Part Two 2024 1080p REPACK x264").contentType == ContentType::Movie);
}

TEST_CASE("bilingual RuTracker titles drop the Cyrillic half", "[nameparser]")
{
    CHECK(P("Ведьмак 3 / The Witcher 3").cleanTitle == "The Witcher 3");
    // Pure-Latin titles are untouched.
    CHECK(P("The Witcher 3").cleanTitle == "The Witcher 3");
}

TEST_CASE("classifyByFiles: payload extensions decide the type", "[nameparser]")
{
    CHECK(NameParser::classifyByFiles({"setup.exe", "data1.bin", "data2.bin"}) == ContentType::Game);
    CHECK(NameParser::classifyByFiles({"Movie.2024.1080p.mkv"}) == ContentType::Movie);
    CHECK(NameParser::classifyByFiles({"Show.S01E01.mkv", "Show.S01E02.mkv", "Show.S01E03.mkv"}) == ContentType::Series);
    CHECK(NameParser::classifyByFiles({"readme.txt"}) == ContentType::Unknown);
    // A game with a bundled intro video still reads as a game (payload dominates).
    CHECK(NameParser::classifyByFiles({"game.exe", "d3d.dll", "intro.mkv"}) == ContentType::Game);
}

// The category filter falls back to the parsed type when no manual category is
// set. These are the mappings it relies on; if the parser stops answering for a
// shape, "Movies" silently hides items again (the beta7 report, point 4).
TEST_CASE("parsed content type backs the category fallback", "[nameparser][category]")
{
    auto cat = [](const char *raw) {
        switch (NameParser::parse(QString::fromUtf8(raw)).contentType) {
        case ContentType::Movie:  return QStringLiteral("Movies");
        case ContentType::Series: return QStringLiteral("Series");
        case ContentType::Game:   return QStringLiteral("Games");
        case ContentType::Unknown: return QString();
        }
        return QString();
    };

    CHECK(cat("Breaking Bad S05E14") == QStringLiteral("Series"));
    CHECK(cat("The.Last.of.Us.S01E01.1080p.WEB.h264") == QStringLiteral("Series"));
    CHECK(cat("Oppenheimer.2023.1080p.BluRay.x264") == QStringLiteral("Movies"));
    CHECK(cat("Dune Part Two 2024 2160p") == QStringLiteral("Movies"));
    CHECK(cat("Cyberpunk.2077.v2.1-RUNE") == QStringLiteral("Games"));
    CHECK(cat("Hogwarts Legacy Deluxe Edition [FitGirl Repack]") == QStringLiteral("Games"));
}

TEST_CASE("what a repack bundles with the game is not its title", "[nameparser]")
{
    CHECK(P("DELTARUNE: Game + Soundtrack Bundle (v14/Chapters 1-4, ENG/JAP) [FitGirl Repack, Selective Download - from 275 MB]")
              .cleanTitle == "Deltarune");
    CHECK(P("Hollow Knight + 4 DLCs [FitGirl Repack]").cleanTitle == "Hollow Knight");
    CHECK(P("Celeste + Bonus Content [FitGirl Repack]").cleanTitle == "Celeste");
    CHECK(P("SEXNATURAL: MILFs Must Be Filled (Build 25166686 + Wallpapers 18+, MULTi30) [FitGirl Repack]")
              .cleanTitle == "Sexnatural: Milfs Must Be Filled");
    // Punctuation left at the end once an edition is gone.
    CHECK(P("Silent Hill: Townfall \u2013 Digital Deluxe Edition, v1.0 [FitGirl Repack]").cleanTitle
          == "Silent Hill: Townfall");
}

TEST_CASE("GOG installer names: underscores, version, build and platform go", "[nameparser]")
{
    const auto g = P("LEGO_The_Lord_of_The_Rings_1.0_(75536)_win_gog");
    CHECK(g.cleanTitle == "Lego The Lord Of The Rings");
    CHECK(g.contentType == ContentType::Game);
    CHECK(g.repackerTag == "GOG");
    CHECK(P("LEGO Pirates of the Caribbean - The Video Game [GOG]").cleanTitle
          == "Lego Pirates Of The Caribbean - The Video Game");
    // A plain number in a title is not a version.
    CHECK(P("Cyberpunk 2077 [GOG]").cleanTitle == "Cyberpunk 2077");
}

TEST_CASE("A season pack is a series, named by what comes before the season", "[nameparser]")
{
    const auto a = P("Reacher (2022) Season 1 S01 + Extras (1080p BluRay x265 HEVC 10bit EAC3 5.1 Ghost) [QxR]");
    CHECK(a.cleanTitle == "Reacher");
    CHECK(a.year == 2022);
    CHECK(a.season == 1);
    CHECK(a.episode == -1);
    CHECK(a.contentType == ContentType::Series);

    const auto b = P("Reacher.S01.COMPLETE.720p.AMZN.WEBRip.x264-GalaxyTV");
    CHECK(b.cleanTitle == "Reacher");
    CHECK(b.contentType == ContentType::Series);

    const auto c = P("True Detective S01-S04 1080p");
    CHECK(c.cleanTitle == "True Detective");
    CHECK(c.season == 1);

    // every season: a series, and no season pretended
    const auto d = P("The Office Complete Series 1080p");
    CHECK(d.contentType == ContentType::Series);
    CHECK(d.season == -1);

    // a film is still a film
    CHECK(P("Spider-Man.Brand.New.Day.2026.1080p.WEB-DL.x264").contentType == ContentType::Movie);
}

TEST_CASE("what follows a film's year is not its title", "[nameparser]")
{
    // Real names that got no cover: TMDB was asked for "You Can See Everything
    // Amzn -chortle Dub Hdrezka" and "Avengers Doomsday Hdcamrip - - 2 6gb".
    const auto a = P("You.Can.See.Everything.2026.1080p.AMZN.WEB-DL.DDP5.1.Atmos.H.264-CHORTLE.DUB.HDrezka.mkv");
    CHECK(a.cleanTitle == "You Can See Everything");
    CHECK(a.year == 2026);
    CHECK(a.contentType == ContentType::Movie);
    const auto b = P("Avengers Doomsday (2026) 1080p HDCAMRip - x264 - 2.6GB");
    CHECK(b.cleanTitle == "Avengers Doomsday");
    CHECK(b.year == 2026);

    // "V2" is a version, the "1080p" after it is not part of it.
    const auto v = P("Avengers.Doomsday.2026.V2.1080p.NEW.SOURCE.HDTS.CLEAN.English.Mic.Audio.x264.CHS-BOTHD");
    CHECK(v.cleanTitle == "Avengers Doomsday");
    CHECK(v.year == 2026);

    // The title comes after the year: it stays.
    CHECK(P("2024 Dune Part Two 1080p").cleanTitle == "Dune Part Two");
    CHECK(P("[Group] 2024 Dune Part Two 1080p").cleanTitle == "Dune Part Two");
    CHECK(P("\u0414\u044e\u043d\u0430 (2021) / Dune 1080p").cleanTitle == "Dune");
    // A year in the title, then the release's.
    CHECK(P("1917.2019.1080p.BluRay.x264-GRP").cleanTitle == "1917");
    CHECK(P("Blade.Runner.2049.2017.2160p.AMZN.WEB-DL-GRP").cleanTitle == "Blade Runner 2049");
}
