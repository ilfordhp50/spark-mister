// Checks the box art finder's name matching (tools/test-artmatch.sh).
#include "../src/artmatch.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace spark;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

int main() {
    std::vector<std::string> names = {
        "Super Mario World (USA)", "Super Mario World (Europe) (Rev 1)", "Super Mario World 2 - Yoshi's Island (USA)",
        "Legend of Zelda, The - A Link to the Past (USA)", "Legend of Zelda, The - A Link to the Past (Japan)",
        "Street Fighter II Turbo (USA) (Rev 1)", "Street Fighter II - The World Warrior (USA)",
        "Chrono Trigger (USA)", "Chrono Trigger (USA) (Beta)", "Final Fantasy III (USA) (Rev 1)",
        "Mega Man X (USA) (Rev 1)", "Mega Man X2 (USA)", "Donkey Kong Country (USA) (Rev 2)",
        "Pocky & Rocky (USA)", "Teenage Mutant Ninja Turtles IV - Turtles in Time (USA)", "Tetris & Dr. Mario (USA)"};
    std::vector<artmatch::Parsed> parsed;
    for (auto& n : names) parsed.push_back(artmatch::parse(n));
    auto guess = [&](const std::string& stem) { return artmatch::best_guess(names, parsed, stem); };
    auto top = [&](const std::string& w, bool q = false) {
        auto s = artmatch::suggest(names, parsed, w, 3, q);
        return s.empty() ? std::string() : s[0].name;
    };

    // Same title, other region or revision: a sure guess.
    expect(guess("Super Mario World (Japan)") == "Super Mario World (USA)", "SMW Japan -> USA");
    expect(guess("Super Mario World (Europe)") == "Super Mario World (Europe) (Rev 1)", "SMW Europe keeps its region");
    expect(guess("The Legend of Zelda - A Link to the Past (USA)") == "Legend of Zelda, The - A Link to the Past (USA)",
           "leading The");
    expect(guess("Street Fighter 2 Turbo (U) [!]") == "Street Fighter II Turbo (USA) (Rev 1)", "numbers and GoodTools tags");
    expect(guess("Pocky and Rocky (USA)") == "Pocky & Rocky (USA)", "& = and");
    expect(guess("Chrono Trigger (Japan)") == "Chrono Trigger (USA)", "skip the beta");
    expect(guess("TMNT IV - Turtles in Time (USA)") == "", "no guess when unsure");
    expect(guess("Some Homebrew Game (World)") == "", "no guess for unknown games");
    // Suggestions still offer close ones.
    expect(top("Mega Man X (Japan)") == "Mega Man X (USA) (Rev 1)", "Mega Man X first, not X2");
    expect(top("Teenage Mutant Ninja Turtles 4 (USA)") ==
               "Teenage Mutant Ninja Turtles IV - Turtles in Time (USA)", "TMNT 4 suggested");
    // Typed words.
    expect(top("zelda", true).rfind("Legend of Zelda", 0) == 0, "search zelda");
    expect(top("tetris", true) == "Tetris & Dr. Mario (USA)", "search tetris");
    if (!failures) std::printf("artmatch: passed\n");
    return failures ? 1 : 0;
}
