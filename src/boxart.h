// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Box art: downloaded in the background from the libretro thumbnail
// collection into <spark_dir>/boxart/<system>/<name>.png, then decoded and
// shrunk on another thread so the UI never waits on the SD card.
#pragma once

#include "library.h"
#include "screenscraper.h"

#include <SDL.h>

#include <atomic>
#include <condition_variable>
#include <deque>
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
    // While a game runs, downloads wait (the core may be reading the card).
    void set_paused(bool paused) { paused_ = paused; }

    // The game's art, or nullptr while it's being loaded or if there is
    // none. Call from the UI thread only.
    const ArtImage* get(SDL_Renderer* ren, const Game& g);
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
    struct Decoded {
        std::string key;
        std::vector<uint32_t> pixels;  // ARGB8888, empty = no art
        int w = 0, h = 0;
    };

    std::string key_for(const Game& g) const;
    void download_loop();
    void decode_loop();
    // http: if given, HTTP errors aren't failures and *http gets the status.
    int fetch(const std::string& url, const std::string& dest, bool insecure, int* http = nullptr);
    bool try_screenscraper(const Job& job, const std::string& tmp, const std::string& dest);
    void load_missing();

    std::string spark_dir_, art_dir_, base_url_;
    bool github_ = true;  // GitHub's copy of the collection first, libretro's own server if that fails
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
    bool insecure_ = false;
    std::atomic<int> curl_pid_{0};

    // Decoding.
    std::thread dec_thread_;
    std::mutex dec_mu_;
    std::condition_variable dec_cv_;
    std::deque<std::pair<std::string, std::string>> dec_queue_;  // key, file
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
