// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Box art: downloaded in the background from the libretro thumbnail
// collection into <spark_dir>/boxart/<system>/<name>.png, then decoded and
// shrunk on another thread so the UI never waits on the SD card.
#pragma once

#include "artmatch.h"
#include "library.h"
#include "screenscraper.h"

#include <SDL.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace spark {

struct ArtImage {
    SDL_Texture* tex = nullptr;
    int w = 0, h = 0;
};

class BoxArt {
public:
    explicit BoxArt(std::string spark_dir);
    ~BoxArt();

    // Downloads, in this order, art for these games that isn't on the card
    // yet. Replaces any earlier list. Runs until done or stop_downloads().
    void start_downloads(const std::vector<const Game*>& games);
    void stop_downloads();
    // Forget which games weren't found (libretro, ScreenScraper, best
    // guesses), so the next start_downloads asks again. Games set to
    // "No box art" in the finder stay that way.
    void forget_missing();
    // While a game runs, downloads wait (the core may be reading the card).
    void set_paused(bool paused) { paused_ = paused; }

    // The game's art, or nullptr while it's being loaded or if there is
    // none. Call from the UI thread only.
    const ArtImage* get(SDL_Renderer* ren, const Game& g);
    // The plain box, whatever the style (the screensaver's cover wall).
    const ArtImage* get_plain(const Game& g);
    // A dark, blurred 160x120 picture made from the box, for behind it.
    const ArtImage* backdrop(const Game& g);
    // True once if something new is ready to show (call once a frame).
    bool take_changes(SDL_Renderer* ren);
    void clear_cache();

    int downloaded() const { return downloaded_; }
    int missing() const { return missing_; }
    bool downloading() const { return downloading_; }
    // The game whose art is being fetched now ("" if none) and how many wait.
    std::string current(int* waiting) const {
        std::lock_guard<std::mutex> l(dl_mu_);
        if (waiting) *waiting = int(jobs_.size());
        return current_;
    }
    bool offline() const { return offline_; }
    int last_error() const { return last_error_; }  // curl's last failure code, 0 if none
    int from_screenscraper() const { return ss_downloaded_; }
    // The ScreenScraper account (read again by every start_downloads).
    const ScreenScraper& screenscraper() const { return *ss_; }

    // Where the game's picture is (or would be) on the card.
    std::string file_for(const Game& g) const;
    // The game's cover in the public libretro collection on GitHub ("" if
    // Spark has no picture for it), for showing in Discord.
    std::string public_url(const Game& g) const;

    // ---- Box art finder ----
    // "Best guess": after the normal downloads, games still without art get
    // the collection's closest name when it's a sure match.
    void set_guessing(bool on) { guessing_ = on; }
    // Sources: libretro's collection (and best guesses, which come from it)
    // and ScreenScraper. With libretro off and ScreenScraper on, covers that
    // came from libretro are replaced by ScreenScraper's, one by one.
    void set_sources(bool libretro, bool screenscraper) {
        use_libretro_ = libretro;
        use_ss_ = screenscraper;
    }
    // Composed art: box, region flag and a cartridge or disc (artcompose.h).
    // Changing it reloads every picture.
    void set_composed(bool on) {
        if (on != composed_) {
            composed_ = on;
            clear_cache();
        }
    }
    bool composed() const { return composed_; }
    int guessed() const { return guessed_; }
    bool guessing_now() const { return guessing_now_; }
    // Where a game's box art came from, as shown on screen: "libretro",
    // "ScreenScraper", "best guess", "your pick" or "your picture" ("" if
    // it has none). *cart: a real cartridge picture from ScreenScraper too.
    std::string source_of(const Game& g, bool* cart = nullptr) const;
    // What the downloads are doing now: "libretro", "ScreenScraper",
    // "best guess" or "cartridges".
    std::string phase() const;
    // This round of downloads: games done and to do (covers, then
    // cartridges), and a rough guess of the seconds left (-1 until there's
    // enough to go on: a minute of work and a few games).
    void progress(int* done, int* total, int* secs_left) const;
    bool paused() const { return paused_; }
    // Seconds until Spark asks ScreenScraper again after it was busy (0: not waiting).
    int waiting_secs() const;
    // How the last full round ended: *when (unix time, 0 if never) and why
    // it stopped early ("" = it went through every game).
    void last_round(long* when, std::string* stopped) const;

    // The names the collection has for a system (fetched once, kept on the
    // card for 30 days). Blocks; safe from any thread. Empty + *error if not.
    std::shared_ptr<const std::vector<std::string>> names_for(const std::string& system_id, std::string* error,
                                                              std::shared_ptr<const std::vector<artmatch::Parsed>>* parsed = nullptr);
    // Suggestions for a game (path: its file) or for typed words. Blocks.
    std::vector<artmatch::Suggestion> suggest(const std::string& system_id, const std::string& path,
                                              const std::string& query, size_t n, std::string* error);
    // Downloads that name as the game's picture. Blocks.
    bool pick(const std::string& system_id, const std::string& path, const std::string& name, std::string* error,
              std::atomic<int>* pid = nullptr);
    // Uses a picture file (PNG or JPEG) as the game's picture; the file is moved.
    bool use_file(const std::string& system_id, const std::string& path, const std::string& file, std::string* error);
    // Deletes the game's picture, and doesn't look for one again.
    void clear_art(const std::string& system_id, const std::string& path);
    bool has_art(const std::string& system_id, const std::string& path) const;
    // Where a name's picture is online (for the upload page's previews).
    std::string remote_url(const std::string& system_id, const std::string& name) const {
        return url_for(system_id, name);
    }

    // The same, without blocking the TV: each runs on the finder's own
    // thread, newest request first; results come back through finder().
    struct Finder {
        int busy = 0;  // 1 looking up names, 2 downloading the picked one
        std::string error, picked;  // picked = name just used ("" none)
        std::vector<artmatch::Suggestion> results;
        int revision = 0;
    };
    void finder_lookup(const std::string& system_id, const std::string& path);
    void finder_pick(const std::string& system_id, const std::string& path, const std::string& name);
    void finder_clear(const std::string& system_id, const std::string& path);
    Finder finder() const {
        std::lock_guard<std::mutex> l(finder_mu_);
        return finder_state_;
    }
    // A suggestion's picture, fetched in the background: nullptr until it's
    // ready. *failed is set if it couldn't be fetched.
    const ArtImage* preview(SDL_Renderer* ren, const std::string& system_id, const std::string& name, bool* failed);

    // Exposed for tests: how libretro names a file, and its URL.
    static std::string libretro_name(const std::string& stem);
    static const char* libretro_system(const std::string& system_id);

private:
    struct Job {
        std::string system_id, dir, stem;
        std::vector<std::string> names;  // libretro names to try, best first
        Game game;
        bool skip_libretro = false;  // libretro is known not to have it: ScreenScraper only
    };
    struct DecReq {
        std::string key, file;
        std::string support, region;  // composed art only
        std::string cart, label;      // real cartridge photo / label scan, if downloaded
        bool composed = false;
        bool backdrop = false;
    };
    struct Decoded {
        std::string key;
        std::vector<uint32_t> pixels;  // ARGB8888, empty = no art
        int w = 0, h = 0;
        bool composed = false;
    };

    std::string key_for(const Game& g) const;
    static std::string key_of(const std::string& system_id, const std::string& path);
    const ArtImage* get_file(const std::string& key, const std::string& file);
    const ArtImage* get_req(DecReq req);
    // Fetches one name into dest (following GitHub's links). 0 = done,
    // 22 = not in the collection, else curl's error.
    int download_name(const std::string& system_id, const std::string& name, const std::string& dest,
                      std::atomic<int>* pid);
    void finder_post(std::function<void()> task, const std::string& preview_key = "");
    void finder_loop();
    void run_guesses(int* net_failures);
    void note_fresh(const std::string& key);
    void download_loop();
    void decode_loop();
    // http: if given, HTTP errors aren't failures and *http gets the status.
    int fetch(const std::string& url, const std::string& dest, bool insecure, int* http = nullptr,
              std::atomic<int>* pid = nullptr);
    bool try_screenscraper(const Job& job, const std::string& tmp, const std::string& dest);
    // Real cartridge and disc pictures from ScreenScraper, next to the box:
    // boxart/<system>/carts/<name>.png (a photo) and labels/<name>.png (a
    // scan of the label). Asked for once per game (cart-tried.txt).
    std::string cart_file(const std::string& key) const;
    std::string label_file(const std::string& key) const;
    void save_carts(const ScreenScraper::Media& m, const std::string& key, const ScreenScraper::Fetch& get,
                    const std::string& tmp);
    void run_carts(int* net_failures);
    // Makes sure ScreenScraper can be asked: if it was busy or the network
    // dropped, waits (30 s, then longer, about an hour in all) and signs in
    // again. False if it can't be used this round.
    bool ensure_ss(int* waits);
    std::atomic<long> wait_end_{0};  // steady-clock seconds when the wait ends (0: none)
    std::string stop_reason_;        // why this round stopped early (dl_mu_)
    long last_when_ = 0;             // the last round: when it ended (dl_mu_)
    std::string last_stopped_;       // ...and why, "" if it finished (dl_mu_)
    void note_stop(const std::string& why);
    std::vector<std::pair<std::string, Game>> cart_games_;  // key, game: may get a real cart (dl_mu_)
    std::set<std::string> cart_tried_;                     // keys ScreenScraper was asked about (dl_mu_)
    std::atomic<int> carts_{0};
    std::map<std::string, std::string> sources_;  // key -> libretro/screenscraper/guess/pick/upload (dl_mu_)
    void set_source(const std::string& key, const std::string& src);
    std::atomic<int> phase_{0};
    std::atomic<int> run_done_{0}, run_total_{0};
    mutable std::mutex rate_mu_;
    std::deque<std::pair<double, int>> rate_;  // (seconds, run_done_) samples (rate_mu_)
    void note_done();
    std::atomic<bool> use_libretro_{true}, use_ss_{true};
    std::string raw_source(const std::string& key) const;  // libretro/screenscraper/guess/pick/upload (dl_mu_ held)  // 0 libretro, 1 ScreenScraper, 3 cartridges
    void load_missing();

    std::string spark_dir_, art_dir_, base_url_;
    std::atomic<bool> github_{true};  // GitHub's copy of the collection first, libretro's own server if that fails
    std::string url_for(const std::string& system_id, const std::string& name) const;

    // Downloads.
    std::thread dl_thread_;
    mutable std::mutex dl_mu_;
    std::string current_;
    std::condition_variable dl_cv_;
    std::deque<Job> jobs_;
    std::set<std::string> missing_set_;  // "system/stem" known not to exist
    std::set<std::string> ss_missing_set_;  // ...and not on ScreenScraper either
    std::unique_ptr<ScreenScraper> ss_;
    std::atomic<int> ss_downloaded_{0};
    std::atomic<bool> dl_stop_{false}, paused_{false}, downloading_{false}, offline_{false};
    std::atomic<int> downloaded_{0}, missing_{0}, last_error_{0};
    int logged_ = 0;
    std::atomic<bool> insecure_{false};
    std::string api_base_;  // GitHub's API, for the names in the collection

    // Best guesses.
    std::atomic<bool> guessing_{false}, guessing_now_{false};
    std::atomic<int> guessed_{0};
    std::vector<std::pair<std::string, std::string>> guess_games_;  // system id, path (dl_mu_)
    std::set<std::string> guess_tried_;  // keys already guessed at (dl_mu_)
    std::set<std::string> cleared_;      // keys the player cleared: never fetched again (dl_mu_)

    // Names in the collection, per system.
    struct Index {
        std::shared_ptr<const std::vector<std::string>> names;
        std::shared_ptr<const std::vector<artmatch::Parsed>> parsed;
    };
    std::mutex index_mu_;  // one lookup at a time
    std::map<std::string, Index> indexes_;

    // The finder's thread.
    std::thread finder_thread_;
    mutable std::mutex finder_mu_;
    std::condition_variable finder_cv_;
    std::deque<std::pair<std::string, std::function<void()>>> finder_tasks_;  // (preview key or "", task)
    int lookup_gen_ = 0;
    bool finder_stop_ = false;
    Finder finder_state_;
    std::atomic<int> finder_pid_{0};
    std::map<std::string, int> previews_;  // "system/name" -> 0 fetching, 1 ready, 2 failed (finder_mu_)
    int preview_count_ = 0;
    std::atomic<int> curl_pid_{0};

    // Decoding.
    std::thread dec_thread_;
    std::mutex dec_mu_;
    std::condition_variable dec_cv_;
    std::deque<DecReq> dec_queue_;
    bool composed_ = false;
    std::vector<Decoded> decoded_;
    bool dec_stop_ = false;
    std::atomic<bool> changed_{false};

    // UI thread only.
    std::map<std::string, ArtImage> cache_;  // key -> texture (tex null = none)
    std::list<std::string> lru_;
    std::set<std::string> pending_;
    std::vector<std::string> fresh_;  // downloaded since the last take_changes (dl_mu_)
};

}  // namespace spark
