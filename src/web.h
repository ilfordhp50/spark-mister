// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The upload page: a small web server inside Spark. On a phone or PC on the
// same network, open http://<MiSTer's address>, type the PIN Spark shows,
// and drop games or BIOS files on the page: Spark works out which system
// each file is for and puts it in the right folder. The ScreenScraper
// account can be typed there too.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spark {

// Where an uploaded file goes.
struct Placement {
    std::string folder;  // relative to the SD root, e.g. "games/SNES"; empty = ask
    std::string label;   // "Super Nintendo", "PlayStation BIOS"...
    std::string name;    // file name to save as (BIOS files get their fixed name)
    std::vector<std::pair<std::string, std::string>> options;  // when asking: id, label
};

// Works out where `name` (already saved at `path`) belongs, or the choices
// to offer. `root` is the SD card root (to find existing folders and .cue
// files). Exposed for tests.
Placement place_upload(const std::string& root, const std::string& path, const std::string& name);
// Where a file goes once the player picked an option id from Placement::options.
// The files that make up the game at `rel` (relative to root): a .cue and
// its tracks, a whole .zip for a game inside one, or just the file.
std::vector<std::string> files_of_game(const std::string& root, const std::string& rel);
Placement place_as(const std::string& root, const std::string& name, const std::string& option);

struct BiosCheck {
    std::string system, file, folder, note;
    bool present = false, required = true;
};
std::vector<BiosCheck> check_bios(const std::string& root);

class BoxArt;

class WebServer {
public:
    WebServer(std::string root, std::string spark_dir);
    ~WebServer();

    bool start(int port);  // false if the port can't be opened
    void stop();
    bool running() const { return listen_fd_ >= 0; }
    int port() const { return port_; }
    std::string pin() const { return pin_; }

    // While a game runs, uploads are refused (the core may be reading the card).
    void set_busy(bool busy) { busy_ = busy; }
    // A JSON object with what the page shows about Spark (games, account...).
    void set_status(const std::string& json);
    // What's playing, for the Discord helper on a PC ("" = switched off).
    void set_now_playing(std::string json) {
        std::lock_guard<std::mutex> l(mu_);
        now_playing_ = std::move(json);
    }

    // The library, for the page's "Your games" list: a JSON array, and for
    // each game (path relative to the root) its box art file, also relative.
    // The other discs of games on more than one disc (by disc 1's path), so
    // removing a game removes all of it.
    void set_discs(std::map<std::string, std::vector<std::string>> discs) {
        std::lock_guard<std::mutex> l(mu_);
        discs_ = std::move(discs);
    }
    void set_games(std::string json, std::map<std::string, std::string> art_by_path,
                   std::map<std::string, std::string> system_by_path = {});
    // The box art finder's lookups and downloads (Spark's own BoxArt).
    void set_art(BoxArt* art) { art_ = art; }
    // How many games have details, per system id: (with details, games).
    void set_details_counts(std::map<std::string, std::pair<int, int>> counts) {
        std::lock_guard<std::mutex> l(mu_);
        details_counts_ = std::move(counts);
    }
    // Play history for the Activity section (a JSON object).
    void set_activity(std::string json) {
        std::lock_guard<std::mutex> l(mu_);
        activity_json_ = std::move(json);
    }

    // True once after files were added / the account was changed.
    bool take_library_changed() { return library_changed_.exchange(false); }
    bool take_account_changed() { return account_changed_.exchange(false); }
    bool take_tgdb_changed() { return tgdb_changed_.exchange(false); }
    bool take_radio_changed() { return radio_changed_.exchange(false); }
    // What the TV is doing (game, radio, last played), for the page's Home and
    // Radio sections: a JSON object.
    void set_live(std::string json) {
        std::lock_guard<std::mutex> l(mu_);
        live_ = std::move(json);
    }
    // Radio buttons pressed on the page: play (url), stop, next, prev,
    // favorite (url), volume (value 0-100).
    struct RadioCmd {
        std::string action, url;
        int value = 0;
    };
    std::vector<RadioCmd> take_radio_cmds() {
        std::lock_guard<std::mutex> l(mu_);
        std::vector<RadioCmd> out;
        out.swap(radio_cmds_);
        return out;
    }
    // The page's Sources and Hide systems switches: the TV's settings as JSON
    // (set by the app), and the page's changes (key = a source, or a system id
    // with is_system).
    void set_prefs(std::string json) {
        std::lock_guard<std::mutex> l(mu_);
        prefs_ = std::move(json);
    }
    struct PrefCmd {
        std::string key;
        bool on = false, is_system = false;
    };
    std::vector<PrefCmd> take_pref_cmds() {
        std::lock_guard<std::mutex> l(mu_);
        std::vector<PrefCmd> out;
        out.swap(pref_cmds_);
        return out;
    }
    // The theme maker saved (1), saved and asked to use it (2), or removed (3)
    // spark/theme.ini; 0 = nothing new.
    int take_theme_cmd() { return theme_cmd_.exchange(0); }
    bool take_wallpapers_changed() { return wall_changed_.exchange(false); }
    // A settings backup was put back: Spark reads its files again.
    bool take_restored() { return restored_.exchange(false); }
    // The files in a settings backup (in the spark folder). Accounts and keys
    // are left out on purpose.
    static const std::vector<std::string>& backup_files();
    // A gamelist.xml was added or removed: game details need reading again.
    bool take_details_changed() { return details_changed_.exchange(false); }
    int added() const { return added_; }
    std::string last_added() const;

private:
    struct Request {
        std::string method, path, query;
        std::map<std::string, std::string> headers;  // lower-case names
        long long length = 0;
    };
    void accept_loop();
    void serve(int fd, uint32_t peer);
    bool read_request(int fd, Request& r, std::string& body_start);
    void handle_upload(int fd, const Request& r, std::string& body_start);
    void handle_place(int fd, const std::string& body);
    void handle_account(int fd, const std::string& body);
    void handle_tgdb_key(int fd, const std::string& body);
    void handle_radio(int fd, const std::string& body);
    void handle_prefs(int fd, const std::string& body);
    void handle_theme(int fd, const std::string& body);
    void handle_wallpaper(int fd, const std::string& body);
    void handle_wallpaper_image(int fd, const Request& r, const std::string& rest);
    std::map<std::string, int> read_wallpapers() const;
    bool write_wallpapers(const std::map<std::string, int>& w) const;
    void handle_restore(int fd, const Request& r, const std::string& rest);
    void handle_remove(int fd, const std::string& body);
    void handle_saves(int fd);
    void handle_file(int fd, const std::string& rel);
    // File manager: games/, saves/ and savestates/ only.
    std::string fm_resolve(const std::string& rel, std::string& error) const;
    void handle_fm_list(int fd, const std::string& rel);
    void handle_fm_download(int fd, const std::string& rel);
    void handle_fm_upload(int fd, const Request& r, std::string& rest);
    void handle_fm_change(int fd, const std::string& what, const std::string& body);
    void send_file(int fd, const std::string& path, long long size);
    void handle_art(int fd, const std::string& game);
    void handle_console(int fd, const std::string& id);
    void handle_art_suggest(int fd, const std::string& game, const std::string& query);
    void handle_art_change(int fd, const std::string& what, const std::string& body);
    void handle_art_upload(int fd, const Request& r, std::string& rest);
    void handle_art_missing(int fd);
    void handle_details(int fd);
    void handle_details_upload(int fd, const Request& r, std::string& rest);
    void handle_details_remove(int fd, const std::string& body);
    bool game_system(const std::string& game, std::string* system_id, std::string* error);
    void send_bytes(int fd, const std::string& type, const std::string& body, int max_age);
    void handle_saves_zip(int fd, const std::string& kind, const std::string& folder);
    void handle_speed_down(int fd, long long bytes);
    void handle_speed_up(int fd, const Request& r, std::string& rest);
    std::string net_json() const;
    void sample_net();
    bool remove_game(const std::string& rel, std::vector<std::string>* removed, std::string* error);
    std::string status_json() const;
    void load_pin();

    std::string root_, spark_dir_, upload_dir_;
    std::string pin_;
    int listen_fd_ = -1, port_ = 0;
    std::thread thread_;
    std::atomic<bool> stop_{false}, busy_{false}, library_changed_{false}, account_changed_{false}, tgdb_changed_{false},
        details_changed_{false}, radio_changed_{false}, restored_{false};
    std::atomic<int> added_{0};
    std::atomic<int> theme_cmd_{0};
    std::atomic<bool> wall_changed_{false};
    std::atomic<int> connections_{0};
    mutable std::mutex mu_;  // below
    std::map<std::string, std::pair<int, int>> details_counts_;
    std::condition_variable conn_cv_;
    std::string status_ = "{}", last_added_;
    std::string games_json_ = "[]";
    std::string now_playing_;
    std::string live_ = "{}";
    std::vector<RadioCmd> radio_cmds_;
    std::string prefs_ = "{}";
    std::map<std::string, std::vector<std::string>> discs_;
    std::vector<PrefCmd> pref_cmds_;
    std::string activity_json_ = "{\"sessions\":[],\"systems\":{}}";
    std::map<std::string, std::string> games_;  // relative path -> box art (relative)
    std::map<std::string, std::string> game_systems_;  // relative path -> system id
    BoxArt* art_ = nullptr;
    std::map<std::string, std::string> pending_;  // token -> original name (file in upload_dir_)
    int next_token_ = 1;
    // Network activity: the MiSTer's bytes in/out per second, last minute.
    struct Rate { double rx = 0, tx = 0; };
    std::deque<Rate> net_history_;
    long long net_rx_ = -1, net_tx_ = -1, net_at_ms_ = 0;
    std::string net_iface_;
    struct Transfer { std::string name; long long done = 0, total = 0, start_ms = 0; };
    std::map<int, Transfer> transfers_;  // uploads in progress
    int next_transfer_ = 1;
    // Wrong PINs, per device: 10 wrong in a row locks that device out for a
    // minute, then 2, 4... up to an hour. Other devices aren't affected.
    struct PinTries {
        int bad = 0;
        int rounds = 0;
        long long locked_until = 0;
    };
    std::map<uint32_t, PinTries> pin_tries_;
};

// The MiSTer's IPv4 address on the local network, or "" if none.
std::string local_address();

}  // namespace spark
