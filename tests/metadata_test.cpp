// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Game details: reading Skraper's gamelist.xml and libretro's tables, and
// matching games to them.
#include <cstdio>
#include <string>

#include "../src/metadata.h"

using namespace spark;

static int fails = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                          \
        }                                                                     \
    } while (0)

int main() {
    // ---- gamelist.xml as Skraper writes it ----
    const char* xml = R"XML(<?xml version="1.0"?>
<gameList>
  <provider><System>Super Nintendo</System></provider>
  <game id="1234" source="ScreenScraper.fr">
    <path>./Super Metroid (Japan, USA) (En,Ja).sfc</path>
    <name>Super Metroid</name>
    <desc>Samus goes back to Zebes &amp; finds &quot;Ridley&quot;.
Second line &#233;t&#xE9;.</desc>
    <releasedate>19940318T000000</releasedate>
    <developer>Nintendo R&amp;D1</developer>
    <publisher>Nintendo</publisher>
    <genre>Action-Adventure</genre>
    <players>1</players>
  </game>
  <game>
    <path>./sub/F-Zero (USA).sfc</path>
    <name>F-Zero</name>
    <desc><![CDATA[Fast <cars>.]]></desc>
    <releasedate>19700101T010000</releasedate>
    <players>0</players>
  </game>
  <game><path>./Nothing Known (USA).sfc</path><name>Nothing</name></game>
  <folder><path>./sub</path><name>sub</name></folder>
</gameList>)XML";
    auto gl = Metadata::parse_gamelist(xml);
    CHECK(gl.size() == 2);
    const GameInfo& sm = gl["Super Metroid (Japan, USA) (En,Ja)"];
    CHECK(sm.year == "1994");
    CHECK(sm.developer == "Nintendo R&D1");
    CHECK(sm.genre == "Action-Adventure");
    CHECK(sm.players == "1");
    CHECK(sm.desc == "Samus goes back to Zebes & finds \"Ridley\".\nSecond line \xC3\xA9t\xC3\xA9.");
    const GameInfo& fz = gl["F-Zero (USA)"];
    CHECK(fz.desc == "Fast <cars>.");
    CHECK(fz.year.empty());     // 1970-01-01 means "no date"
    CHECK(fz.players.empty());  // 0 means unknown

    // ---- libretro's clrmamepro tables ----
    const char* dat = R"DAT(clrmamepro (
	name "Nintendo - Super Nintendo Entertainment System"
	description "Nintendo - Super Nintendo Entertainment System"
)

game (
	comment "Super Metroid (USA, Europe) (En,Ja)"
	releaseyear "1994"
	rom ( crc 45913E52 )
)

game (
	comment "Super Metroid (Japan) (En,Ja)"
	releaseyear "1994"
	rom ( crc BED9186B )
)

game (
	comment "F-Zero (USA)"
	users 2
	rom ( crc AA0E31DE )
)
)DAT";
    auto years = Metadata::parse_dat(dat, "releaseyear");
    CHECK(years.size() == 2);
    CHECK(years["Super Metroid (Japan) (En,Ja)"] == "1994");
    auto users = Metadata::parse_dat(dat, "users");
    CHECK(users.size() == 1 && users["F-Zero (USA)"] == "2");

    // ---- Matching ----
    Metadata::Table t;
    GameInfo jp, us, beta;
    jp.genre = "Japan's";
    us.genre = "USA's";
    beta.genre = "Beta's";
    t.add("Super Metroid (Japan) (En,Ja)", jp);
    t.add("Super Metroid (USA, Europe) (En,Ja)", us);
    t.add("Mega Man X (USA) (Beta)", beta);
    // Exact name.
    CHECK(t.find("Super Metroid (Japan) (En,Ja)") && t.find("Super Metroid (Japan) (En,Ja)")->genre == "Japan's");
    // Same title, a region it shares.
    CHECK(t.find("Super Metroid (Japan, USA) (En,Ja)") != nullptr);
    CHECK(t.find("Super Metroid (Europe) (En,Fr,De)")->genre == "USA's");
    // Same title, no region in common: still found.
    CHECK(t.find("Super Metroid (Brazil)") != nullptr);
    // A beta is used when it's all there is.
    CHECK(t.find("Mega Man X (USA)") && t.find("Mega Man X (USA)")->genre == "Beta's");
    // Different title: nothing.
    CHECK(t.find("Metroid Fusion (USA)") == nullptr);
    // Adding the same name again fills in more fields.
    GameInfo more;
    more.year = "1994";
    t.add("Super Metroid (Japan) (En,Ja)", more);
    CHECK(t.find("Super Metroid (Japan) (En,Ja)")->year == "1994");
    CHECK(t.find("Super Metroid (Japan) (En,Ja)")->genre == "Japan's");

    // ---- Wording ----
    GameInfo g;
    g.year = "1994";
    g.genre = "Action, Platform";
    g.players = "1";
    CHECK(g.summary() == "1994 \xC2\xB7 Action \xC2\xB7 1 player");
    g.players = "1-2";
    CHECK(g.players_text() == "1-2 players");
    GameInfo none;
    CHECK(none.summary().empty() && none.empty());

    if (fails) {
        std::fprintf(stderr, "%d check(s) failed\n", fails);
        return 1;
    }
    std::printf("metadata: all checks passed\n");
    return 0;
}
