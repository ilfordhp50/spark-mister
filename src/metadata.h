// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Game details: description, genre, year, developer, publisher, players.
//
// Two sources, the second winning where both have something:
//  - libretro's game database (github.com/libretro/libretro-database,
//    "metadat"): year, genre, developer, publisher and players for most
//    cartridge and disc games, no descriptions. Downloaded once per system
//    and kept in spark/meta/libretro-<system>.tsv for 30 days.
//  - EmulationStation gamelist.xml files, as Skraper writes them: the same
//    plus descriptions. Read from spark/meta/<system>.xml and from a
//    gamelist.xml in any folder that holds games.
// Games are matched by file name, then by title (any region or revision).
#pragma once

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spark {

struct GameInfo {
    std::string desc, genre, year, developer, publisher, players;
    // Where they came from, as shown on screen ("libretro", "your Skraper
    // list", "TheGamesDB", "Wikipedia"); "" when unknown.
    std::string facts_from, desc_from;
    bool empty() const {
        return desc.empty() && genre.empty() && year.empty() && developer.empty() && publisher.empty() &&
               players.empty();
    }
    // "1994 · Action · 1 player" (only what's known).
    std::string summary() const;
    // "1 player", "1-2 players", "2 players"; "" if unknown.
    std::string players_text() const;
};

class Metadata {
public:
    explicit Metadata(std::string spark_dir);
    ~Metadata();

    // What to look up: each game's system id and file path. Starts (or
    // restarts) the background work: reading the tables on the card,
    // gamelist.xml files, and downloading what's missing.
    struct Wanted {
        std::string system_id, path;
    };
    // refresh: download libretro's tables again even if they're recent.
    void start(std::vector<Wanted> games, bool refresh = false);
    void stop();
    // While a game runs, downloads wait.
    void set_paused(bool paused) { paused_ = paused; }

    // Details for a game (empty while loading or if nothing is known).
    GameInfo get(const std::string& system_id, const std::string& path) const;
    // True once after new details have arrived (call once a frame).
    bool take_changes() { return changed_.exchange(false); }
    bool busy() const { return busy_; }
    // Downloading libretro's tables: systems done and to do.
    int systems_done() const { return sys_done_; }
    int systems_total() const { return sys_total_; }
    // Which of its sources to use: libretro's tables, gamelist.xml files.
    void set_sources(bool libretro, bool gamelists) {
        use_libretro_ = libretro;
        use_gamelists_ = gamelists;
        changed_ = true;
    }
    // The system whose tables are downloading right now ("" if none).
    std::string downloading() const {
        std::lock_guard<std::mutex> l(mu_);
        return downloading_;
    }
    // Systems whose tables couldn't be downloaded (and none were saved).
    int failed() const { return failed_; }

    // ---- Parsing, public for tests ----
    // An EmulationStation gamelist.xml: file stem (from <path>) -> details.
    static std::map<std::string, GameInfo> parse_gamelist(const std::string& xml);
    // A libretro clrmamepro .dat: game (comment "name" <field> "value" ...)
    // -> name -> value of `field`.
    static std::map<std::string, std::string> parse_dat(const std::string& dat, const std::string& field);

    // A system's details: by exact file stem, then by tidied title.
    struct Table {
        std::map<std::string, GameInfo> by_name;
        std::map<std::string, std::vector<std::string>> by_title;  // title key -> names
        void add(const std::string& name, const GameInfo& g);
        // nullptr if nothing fits.
        const GameInfo* find(const std::string& stem) const;
    };
    static std::string title_key(const std::string& name);

private:
    void run(std::vector<Wanted> games, unsigned gen);
    bool load_libretro(const std::string& system_id, Table& out, unsigned gen);
    int fetch(const std::string& url, const std::string& dest);

    std::string dir_;  // spark/meta
    std::string base_url_;
    mutable std::mutex mu_;
    std::map<std::string, Table> libretro_;   // system id -> table
    std::map<std::string, Table> gamelists_;  // system id -> table
    std::string downloading_;                 // under mu_
    std::atomic<int> failed_{0};
    std::atomic<int> sys_done_{0}, sys_total_{0};
    std::atomic<bool> use_libretro_{true}, use_gamelists_{true};
    std::thread thread_;
    std::atomic<unsigned> gen_{0};
    std::atomic<bool> refresh_{false};
    std::atomic<bool> paused_{false}, changed_{false}, busy_{false}, insecure_{false};
    std::atomic<int> curl_pid_{0};
};

}  // namespace spark
