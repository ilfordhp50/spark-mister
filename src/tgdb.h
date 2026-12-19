// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Game details from TheGamesDB (thegamesdb.net), for games that have no
// description from a gamelist.xml.
//
// Like the Wikipedia lookup, a game is looked up when its details are
// opened: one search by name on that game's platform, which brings the
// description, genres, players, release date, developers and publishers.
// The answer (or that there was none) is kept in spark/meta/tgdb-<system>.tsv,
// so each game costs one request, once. Genre, developer and publisher
// names come from three lists fetched once and kept for 90 days.
//
// The API key: built in with -DSPARK_TGDB_APIKEY (CI passes the
// TGDB_APIKEY secret), or apikey= in spark/thegamesdb.ini on the card.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "metadata.h"  // GameInfo

namespace spark {

class TheGamesDB {
public:
    explicit TheGamesDB(std::string spark_dir);
    ~TheGamesDB();

    bool has_key() const { return !key_.empty(); }
    bool own_key() const { return own_key_; }  // the user's, from thegamesdb.ini
    // What TheGamesDB knew about the game. *found: it had the game;
    // *pending: still looking.
    GameInfo get(const std::string& system_id, const std::string& path, bool* found = nullptr,
                 bool* pending = nullptr);
    // Look the game up in the background, if it hasn't been.
    void want(const std::string& system_id, const std::string& path, const std::string& title);
    void set_paused(bool p) { paused_ = p; }
    // Forget "not found" answers (and a refused key), so those are asked again.
    void retry_missing();
    bool take_changes() { return changed_.exchange(false); }
    // Lookups left this month (-1: not known yet), and why lookups stopped ("" if they didn't).
    int remaining() const { return remaining_; }
    std::string problem() const;

    // ---- Public for tests ----
    struct Hit {
        bool found = false;
        GameInfo info;  // names of genres/developers/publishers not filled in
        std::vector<std::string> genres, developers, publishers;  // their ids
    };
    // A ByGameName answer (JSON) -> the game that is clearly this one, if any.
    static Hit pick(const std::string& json, const std::string& title);
    // TheGamesDB's platform id for a Spark system, 0 if none.
    static int platform(const std::string& system_id);
    // {"data":{"genres":{"1":{"id":1,"name":"Action"}}}} -> id -> name
    static std::map<std::string, std::string> names(const std::string& json, const std::string& list);

private:
    struct Job {
        std::string system_id, stem, title;
    };
    void run();
    void load(const std::string& system_id);  // under mu_
    bool load_names();                        // worker thread
    int fetch(const std::string& url, const std::string& dest);
    void note_allowance(const std::string& json);

    std::string dir_, base_, key_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::map<std::string, std::map<std::string, std::pair<bool, GameInfo>>> cache_;  // system -> stem -> (found, info)
    std::map<std::string, bool> loaded_;
    std::deque<Job> jobs_;
    std::map<std::string, bool> queued_;
    std::map<std::string, std::string> genre_names_, dev_names_, pub_names_;
    bool names_loaded_ = false;
    std::string problem_;
    std::thread thread_;
    bool stop_ = false, refused_ = false, own_key_ = false;
    std::atomic<bool> paused_{false}, changed_{false}, cert_warned_{false};
    std::atomic<int> curl_pid_{0}, remaining_{-1};
};

}  // namespace spark
