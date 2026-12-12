// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Updates. Every release publishes, on the repository's "db" branch:
//   spark_db.json       a database in MiSTer Downloader's format, so
//                       update_all installs new versions (once Spark's
//                       section is in /media/fat/downloader.ini)
//   spark_version.json  {"version": "0.2.0", "notes": "..."}
// Settings > Updates reads the same files to update Spark from Spark.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace spark {

class Updater {
public:
    enum class State { Idle, Checking, UpToDate, Available, Installing, Installed, Failed };

    Updater(std::string root, std::string spark_dir);
    ~Updater();

    void check();    // in the background
    void install();  // in the background, after check() found a new version

    State state() const { return state_; }
    std::string latest() const;
    std::string notes() const;
    std::string error() const;
    int done() const { return done_; }
    int total() const { return total_; }

    // Spark's section in /media/fat/downloader.ini, read by update_all.
    static bool update_all_enabled(const std::string& root);
    static bool set_update_all(const std::string& root, bool on);
    // Removes Spark from the card (not the games, not other scripts).
    static void uninstall(const std::string& root, const std::string& spark_dir);

    // "0.10.0" > "0.9.2". Exposed for tests.
    static bool newer(const std::string& a, const std::string& b);
    static std::string md5_file(const std::string& path);

    std::string base_url;  // where spark_db.json is (SPARK_UPDATE_BASE for tests)

private:
    void run_check();
    void run_install();
    void fail(const std::string& why);
    void join();

    std::string root_, spark_dir_;
    std::atomic<State> state_{State::Idle};
    std::atomic<int> done_{0}, total_{0};
    mutable std::mutex mu_;
    std::string latest_, notes_, error_;
    std::thread thread_;
};

}  // namespace spark
