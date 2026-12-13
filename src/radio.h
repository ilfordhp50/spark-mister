// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Internet radio. curl downloads the stream (it handles HTTPS and
// redirects), Spark takes the song titles out of it (ICY metadata), and the
// MP3 goes on to mpg123, which ships with MiSTer's Linux and plays through
// the menu core's sound. Only MP3 streams play.
#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spark {

struct Station {
    std::string name, url, about;
    bool own = false;  // added by the user (spark/radio.tsv), so it can be removed
};

class Radio {
public:
    enum class State { Off, Connecting, Playing, Error };

    explicit Radio(std::string spark_dir);
    ~Radio();

    // Spark's starter stations, then the user's own.
    static const std::vector<Station>& builtin();
    static std::vector<Station> load_own(const std::string& spark_dir);
    static bool save_own(const std::string& spark_dir, const std::vector<Station>& own);
    void reload();  // after the upload page changed radio.tsv
    const std::vector<Station>& stations() const { return stations_; }

    bool favorite(const std::string& url) const;
    void toggle_favorite(const std::string& url);

    void play(const Station& s);
    void stop();
    void set_volume(int percent);  // 0-100; applied by restarting the player
    int volume() const { return volume_; }

    State state() const { return state_; }
    std::string playing_url() const;
    std::string playing_name() const;
    std::string title() const;  // the song, if the station says
    std::string error() const;
    long long since() const { return since_; }  // when the station was started (Unix time)
    bool take_changes() { return changed_.exchange(false); }

    // ICY metadata: StreamTitle='...'; -> the title.
    static std::string stream_title(const std::string& meta);
    // The stream's audio, with the metadata blocks taken out. `left` counts
    // down to the next block; state carries a block split across reads.
    struct IcyState {
        long metaint = 0, left = 0;
        int meta_len = -1;  // -1: next byte is a length
        std::string meta;
    };
    static void deicy(IcyState& st, const char* data, size_t n, std::string& audio, std::vector<std::string>& metas);

private:
    void run(Station s, unsigned gen);
    void set_state(State s, const std::string& err = "");
    void kill_children();

    std::string dir_;
    std::vector<Station> stations_;
    std::vector<std::string> favorites_;
    int volume_ = 70;

    mutable std::mutex mu_;
    std::string url_, name_, title_, error_;
    std::atomic<State> state_{State::Off};
    std::atomic<bool> changed_{false};
    std::atomic<unsigned> gen_{0};
    std::atomic<int> curl_pid_{0}, player_pid_{0};
    std::atomic<int> want_volume_{70};
    std::atomic<long long> since_{0};
    std::thread thread_;
};

}  // namespace spark
