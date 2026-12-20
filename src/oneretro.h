// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Cloud saves with 1Retro (https://1retro.com). Spark installs 1Retro's own
// MiSTer tool (Scripts/1retro-mister, from 1Retro's update_all database) and
// drives it with --json, so its screens can live inside Spark: link with a
// QR code, sync now, sync in the background, sign out.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spark {

class OneRetro {
public:
    enum class State { Unknown, NotInstalled, Installing, NotLinked, Linking, Linked, Problem };
    struct Choice { std::string value, label; };
    struct Setting { std::string key, label, type, value; std::vector<Choice> choices; };
    struct Info {
        State state = State::Unknown;
        std::string account;        // who it's signed in as
        long last_sync = 0;         // unix time, 0 = never
        int saves = 0;              // saves it tracks
        bool watching = false;      // the background watcher is running
        bool at_boot = false;       // and starts when the MiSTer does
        bool paused = false;        // stopped while the 1Retro screen is open; starts again on leaving
        std::vector<Setting> settings;
        std::string version;
        // Linking
        std::string link_url, code;
        long code_expires = 0;      // unix time
        // What it's doing now ("" = nothing) and the last thing that went wrong.
        std::string busy, problem;
        int uploaded = 0, downloaded = 0;  // during a sync
        long last_result = 0;       // unix time the last sync finished (this session)
        std::string last_summary;   // "3 saves up, 1 down"
    };

    // One thing a sync moved, for Apps > 1Retro > Recent activity.
    struct Activity {
        long time = 0;      // unix time
        std::string kind;   // 1Retro's name: Uploaded, Downloaded, SaveStateUploaded, ...
        std::string path;   // saves/SNES/Chrono Trigger (USA).sav
        std::string name;   // the game's name, when 1Retro gives one
    };
    std::vector<Activity> activity() const;  // newest first

    OneRetro(std::string root, std::string spark_dir);
    ~OneRetro();

    Info info() const;
    bool installed() const;

    // All of these return at once; the work runs on a thread of its own.
    void refresh();
    // The background watcher holds 1Retro's state, so nothing else can ask
    // about it while it runs. Like 1Retro's own menu, Spark pauses it while
    // its 1Retro screen is open and starts it again on the way out.
    void pause();
    void resume();
    void install();
    void start_link();         // a new code
    void sync_now();
    void set_background(bool on);
    void set_setting(const std::string& key, const std::string& value);
    void sign_out();
    // Bumped whenever info() changes, so the screen knows to redraw.
    int revision() const { return rev_; }
    // Called from the main loop: polls a code while linking.
    void tick();

private:
    struct Result { bool ok = false; std::string json; std::string code, message; };
    using Line = std::function<void(const std::string& json)>;
    Result run(const std::vector<std::string>& args, const Line& on_line = nullptr, int quiet_secs = 0);
    void post(std::function<void()> job);
    void worker();
    void do_refresh();
    void do_install();
    void do_link();
    void do_poll();
    void do_sync();
    void set(const std::function<void(Info&)>& f);
    std::string bin() const;

    std::string root_, spark_dir_;
    std::string last_state_;
    bool open_ = false;  // the 1Retro screen is open (worker thread only)
    void start_watcher(const char* why);  // the last state line written to the 1Retro log
    std::vector<Activity> activity_;  // oldest first, at most kMaxActivity
    void record(const Activity& a);
    mutable std::mutex mu_;
    Info info_;
    std::atomic<int> rev_{0};
    std::deque<std::function<void()>> jobs_;
    std::condition_variable cv_;
    bool stop_ = false, polling_ = false;
    long next_poll_ = 0;
    int poll_every_ = 4;
    std::thread thread_;
};

}  // namespace spark
