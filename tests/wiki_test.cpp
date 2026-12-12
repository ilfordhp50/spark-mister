// Checks how Wikipedia's answers are picked (tools/test-wiki.sh).
#include "../src/wiki.h"

#include <cstdio>
#include <string>

using namespace spark;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

// One page of a search answer (formatversion=2).
static std::string page(int index, const std::string& title, const std::string& desc, const std::string& extract) {
    return "{\"pageid\":" + std::to_string(100 + index) + ",\"index\":" + std::to_string(index) + ",\"title\":\"" +
           title + "\",\"description\":\"" + desc + "\",\"extract\":\"" + extract + "\"}";
}
static std::string answer(const std::string& pages) {
    return "{\"batchcomplete\":true,\"query\":{\"pages\":[" + pages + "]}}";
}

int main() {
    // Names.
    expect(Wiki::squash("The Legend of Zelda: A Link to the Past") == Wiki::squash("Legend of Zelda, The - A Link to the Past"),
           "the / punctuation");
    expect(Wiki::squash("Super Metroid (video game)") == "supermetroid", "drops (video game)");
    expect(Wiki::squash("Street Fighter II") == Wiki::squash("Street Fighter 2"), "roman numeral at the end");
    expect(Wiki::squash("Pocky & Rocky") == "pockyandrocky", "&");

    const std::string metroid =
        "Super Metroid is a 1994 action-adventure game developed by Nintendo and Intelligent Systems and published by "
        "Nintendo for the Super Nintendo Entertainment System (SNES).\\nIt is the third game in the Metroid series.";
    // The right page, though not the first result.
    std::string a = answer(page(2, "Super Metroid", "1994 video game", metroid) + "," +
                           page(1, "Metroid (franchise)", "Video game franchise",
                                "Metroid is an action-adventure game franchise created by Nintendo, featuring the bounty "
                                "hunter Samus Aran, on the Super Nintendo and more."));
    std::string got = Wiki::pick(a, "Super Metroid", "SNES");
    expect(got.rfind("Super Metroid is a 1994", 0) == 0, "picks Super Metroid: '" + got + "'");
    expect(got.find('\n') != std::string::npos, "keeps both paragraphs");
    // Same game, but the wrong console: nothing.
    expect(Wiki::pick(a, "Super Metroid", "Genesis").empty(), "wrong console refused");
    // A film of the same name: nothing.
    std::string film = answer(page(1, "Tetris (film)", "2023 film by Jon S. Baird",
                                   "Tetris is a 2023 biographical thriller film about the creation of the Game Boy game Tetris."
                                   " It stars Taron Egerton."));
    expect(Wiki::pick(film, "Tetris", "Gameboy").empty(), "a film refused");
    // A different game whose name only starts the same: nothing.
    std::string other = answer(page(1, "Metroid Fusion", "2002 video game",
                                    "Metroid Fusion is a 2002 action-adventure game developed by Nintendo for the Game Boy "
                                    "Advance. It is the fourth main Metroid game."));
    expect(Wiki::pick(other, "Metroid", "GBA").empty(), "Metroid isn't Metroid Fusion");
    // A subtitle on Wikipedia's side is fine.
    std::string sub = answer(page(1, "Gunstar Heroes", "1993 video game",
                                  "Gunstar Heroes is a 1993 run and gun video game developed by Treasure and published by "
                                  "Sega for the Sega Genesis."));
    expect(!Wiki::pick(sub, "Gunstar Heroes", "Genesis").empty(), "Gunstar Heroes on Genesis");
    // Rubbish in: nothing out.
    expect(Wiki::pick("not json", "Tetris", "Gameboy").empty(), "bad JSON");
    expect(Wiki::pick("{\"batchcomplete\":true}", "Tetris", "Gameboy").empty(), "no results");

    if (!failures) std::printf("wiki: passed\n");
    return failures ? 1 : 0;
}
