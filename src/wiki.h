// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Descriptions from Wikipedia, for games with none from a gamelist.xml.
//
// When a game's details are opened, Spark searches English Wikipedia for
// "<title> video game" and takes the opening paragraphs of the first result
// that is about a video game, has (nearly) the game's name, and mentions the
// game's console. What it found, or that there was nothing, is kept in
// spark/meta/wiki-<system>.tsv so each game is looked up once.
// Wikipedia's text is CC BY-SA: the details screen says where it came from.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace spark {

class Wiki {
public:
    explicit Wiki(std::string spark_dir);
    ~Wiki();

    // The description for a game: "" if none (yet). *pending: still looking.
    std::string get(const std::string& system_id, const std::string& path, bool* pending = nullptr);
    // Look the game up in the background, if it hasn't been.
    void want(const std::string& system_id, const std::string& path, const std::string& title);
    // While a game runs, lookups wait.
    void set_paused(bool p) { paused_ = p; }
    // Forget "no page found" answers, so those games are looked up again.
    void retry_missing();
    // True once after a lookup finished (call once a frame).
    bool take_changes() { return changed_.exchange(false); }

    // ---- Public for tests ----
    // Wikipedia's answer to a search with extracts (JSON) -> the text to show,
    // or "" if no page is clearly this game on this system.
    static std::string pick(const std::string& json, const std::string& title, const std::string& system_id);
    // "The Legend of Zelda: A Link to the Past (video game)" -> "legendofzeldaalinktothepast"
    static std::string squash(const std::string& title);

private:
    struct Job {
        std::string system_id, stem, title;
    };
    void run();
    void load(const std::string& system_id);  // under mu_
    int fetch(const std::string& url, const std::string& dest);

    std::string dir_, base_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::map<std::string, std::map<std::string, std::string>> cache_;  // system -> stem -> text ("" = none)
    std::map<std::string, bool> loaded_;
    std::deque<Job> jobs_;
    std::map<std::string, bool> queued_;  // system/stem
    std::thread thread_;
    bool stop_ = false;
    std::atomic<bool> paused_{false}, changed_{false}, insecure_{false};
    std::atomic<int> curl_pid_{0};
};

}  // namespace spark
