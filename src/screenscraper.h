// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// ScreenScraper (screenscraper.fr) as a second source of box art, for
// games the libretro collection doesn't have. The player's account goes in
// <spark_dir>/screenscraper.ini (typing a password with a controller is no
// fun). ScreenScraper also wants a developer key for Spark itself: built in
// with -DSPARK_SS_DEVID/-DSPARK_SS_DEVPASSWORD, or devid=/devpassword= in
// the same file.
#pragma once

#include "library.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>

namespace spark {

// Minimal JSON reader, enough for ScreenScraper's answers.
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    std::string str;                                   // String, or Number/Bool as text
    std::vector<Json> items;                           // Array
    std::vector<std::pair<std::string, Json>> fields;  // Object
    const Json& operator[](const std::string& key) const;
    const Json& operator[](size_t i) const;
    std::string text() const { return type == String || type == Number || type == Bool ? str : ""; }
    static bool parse(const std::string& in, Json& out);
};

class ScreenScraper {
public:
    enum class State { NotSetUp, NoDevKey, Checking, SignedIn, BadLogin, Closed, Quota, NetError };
    // Runs curl: GET url into dest; *http gets the HTTP status. Returns
    // curl's exit code (0 = got an answer, whatever its status).
    using Fetch = std::function<int(const std::string& url, const std::string& dest, int* http)>;

    explicit ScreenScraper(std::string spark_dir);

    // Reads screenscraper.ini again (writes an empty one to fill in if
    // there is none). Call from the thread that uses this object.
    void load_account();
    // Asks ScreenScraper whether the account works. Blocking (network).
    void check_login(const Fetch& fetch, const std::string& tmp_file);

    enum class Find { Found, NotFound, Stop };
    // Looks the game up; on Found, *media_url is its box art. Stop means
    // ScreenScraper can't be used any more this session (state() says why).
    Find find_box(const Fetch& fetch, const std::string& tmp_file, const std::string& system_id, const Game& g,
                  std::string* media_url);
    // Everything ScreenScraper has for the game, in one lookup: the box,
    // a photo of the real cartridge or disc ("support-2D") and a scan of
    // its label ("support-texture"). Found means the game is known; any
    // of the three may still be empty.
    struct Media {
        std::string box, cart, label;
    };
    Find lookup(const Fetch& fetch, const std::string& tmp_file, const std::string& system_id, const Game& g,
                Media* out);

    bool usable() const { return state_ == State::SignedIn; }
    // After a Stop: true if it's worth waiting and asking again (the
    // network or ScreenScraper was busy, or too many requests at once),
    // false if it won't work today (bad login, today's limit reached).
    bool worth_waiting() const;
    // Sign in again on the next check_login (after waiting).
    void retry() { set_state(State::Checking, ""); }
    State state() const { return state_; }
    std::string user() const;
    std::string detail() const;  // e.g. "1,204 of 20,000 lookups left today"
    int found() const { return found_; }
    void note_found() { ++found_; }

    static int system_number(const std::string& system_id);  // ScreenScraper's id, 0 if none
    static std::string rom_name(const Game& g);                // what to send as romnom
    // From a jeuInfos answer, the best "box-2D" picture for these tags.
    static std::string pick_box(const Json& answer, const std::string& tags);
    // The best picture of one of these types (best first), for the game's region.
    static std::string pick_media(const Json& answer, const std::string& tags, std::initializer_list<const char*> types);
    // A URL with the password replaced, for the log.
    static std::string hide_secrets(const std::string& url);

    std::string base_url;  // https://api.screenscraper.fr/api2 (SPARK_SS_BASE for tests)

private:
    std::string query(const std::string& page) const;
    void set_state(State s, const std::string& detail);

    std::string spark_dir_;
    std::string user_, password_, devid_, devpassword_;
    std::atomic<State> state_{State::NotSetUp};
    std::atomic<int> found_{0};
    std::atomic<int> last_http_{0};     // the HTTP status of the last failure (0: no answer at all)
    std::atomic<bool> day_limit_{false};  // today's lookups are used up
    std::atomic<int> per_min_{0};       // the account's lookups a minute (0: not known)
    std::chrono::steady_clock::time_point last_req_{};  // (mu_)
    void pace();
    mutable std::mutex mu_;
    std::string shown_user_, detail_;
};

}  // namespace spark
