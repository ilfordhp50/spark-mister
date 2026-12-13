// Checks how TheGamesDB's answers are read (tools/test-tgdb.sh).
#include "../src/tgdb.h"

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

int main() {
    // A search answer: a sequel first, then the game itself under another spelling.
    const std::string ans = R"j({"code":200,"status":"Success","remaining_monthly_allowance":987,"extra_allowance":0,
      "data":{"count":2,"games":[
        {"id":432,"game_title":"Sonic the Hedgehog 2","release_date":"1992-11-24","platform":18,"players":2,
         "overview":"Sonic 2.","genres":[1],"developers":[1296],"publishers":[1]},
        {"id":53,"game_title":"Sonic The Hedgehog","release_date":"1991-06-23","platform":18,"players":1,
         "overview":"Join Sonic as he races through six zones.","genres":[1,8],"developers":[1296],"publishers":[1],
         "alternates":["Sonic the Hedgehog (JP)"]}]}})j";
    auto h = TheGamesDB::pick(ans, "Sonic the Hedgehog");
    expect(h.found, "found the game, not its sequel");
    expect(h.info.desc == "Join Sonic as he races through six zones.", "description");
    expect(h.info.year == "1991", "year from the release date");
    expect(h.info.players == "1", "players");
    expect(h.genres.size() == 2 && h.genres[1] == "8", "genre ids");
    expect(h.developers.size() == 1 && h.developers[0] == "1296", "developer ids");

    auto h2 = TheGamesDB::pick(ans, "Sonic the Hedgehog 2");
    expect(h2.found && h2.info.desc == "Sonic 2.", "the sequel by its own name");
    expect(!TheGamesDB::pick(ans, "Sonic the Hedgehog 3").found, "no near miss");
    expect(!TheGamesDB::pick(ans, "Streets of Rage").found, "nothing for another game");
    expect(!TheGamesDB::pick("{\"data\":{\"count\":0,\"games\":[]}}", "Sonic").found, "empty answer");
    expect(!TheGamesDB::pick("not json", "Sonic").found, "bad answer");

    // A subtitle on one side.
    const std::string sub = R"j({"data":{"games":[{"id":1,"game_title":"Castlevania: Symphony of the Night",
      "release_date":"1997-10-02","overview":"Alucard.","players":0}]}})j";
    auto h3 = TheGamesDB::pick(sub, "Castlevania - Symphony of the Night");
    expect(h3.found && h3.info.players.empty(), "subtitle; 0 players means unknown");

    // An alternate name.
    auto h4 = TheGamesDB::pick(ans, "Sonic the Hedgehog (JP)");
    expect(h4.found, "an alternate name");

    // Name lists, as an object keyed by id.
    auto n = TheGamesDB::names(R"j({"data":{"count":2,"genres":{"1":{"id":1,"name":"Action"},"8":{"id":8,"name":"Platform"}}}})j",
                               "genres");
    expect(n.size() == 2 && n["8"] == "Platform", "genre names");

    expect(TheGamesDB::platform("Genesis") == 18 && TheGamesDB::platform("SNES") == 6, "platform ids");
    expect(TheGamesDB::platform("Nope") == 0, "unknown system");

    if (failures) return 1;
    std::printf("tgdb: all checks passed\n");
    return 0;
}
