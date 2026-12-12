#include <algorithm>
// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "boxart.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO_FAILURE_STRINGS
#include "stb_image.h"

#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fstream>

extern char** environ;

namespace spark {

namespace {

constexpr int kMaxW = 200, kMaxH = 260;  // art is shrunk to fit this
constexpr size_t kMaxTextures = 48;

std::string stem_of(const std::string& path) {
    size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

bool is_file(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

bool looks_like_image(const std::string& p) {
    unsigned char b[8] = {};
    std::ifstream f(p, std::ios::binary);
    f.read(reinterpret_cast<char*>(b), 8);
    return (b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') || (b[0] == 0xFF && b[1] == 0xD8);
}

}  // namespace

const char* BoxArt::libretro_system(const std::string& id) {
    static const std::map<std::string, const char*> names = {
        {"NES", "Nintendo - Nintendo Entertainment System"},
        {"SNES", "Nintendo - Super Nintendo Entertainment System"},
        {"Genesis", "Sega - Mega Drive - Genesis"},
        {"MasterSystem", "Sega - Master System - Mark III"},
        {"Gameboy", "Nintendo - Game Boy"},
        {"GameboyColor", "Nintendo - Game Boy Color"},
        {"GBA", "Nintendo - Game Boy Advance"},
        {"TurboGrafx16", "NEC - PC Engine - TurboGrafx 16"},
        {"PSX", "Sony - PlayStation"},
        {"NeoGeo", "SNK - Neo Geo"},
        {"Atari2600", "Atari - 2600"},
        {"Arcade", "MAME"},
    };
    auto it = names.find(id);
    return it == names.end() ? nullptr : it->second;
}

// libretro replaces &*/:`<>?\| in file names with _ ; " is replaced too
// so the name is also safe on the SD card's FAT file system.
std::string BoxArt::libretro_name(const std::string& stem) {
    std::string out = stem;
    for (char& c : out)
        if (std::strchr("&*/:`<>?\\|\"", c)) c = '_';
    return out;
}

BoxArt::BoxArt(std::string spark_dir)
    : spark_dir_(std::move(spark_dir)), art_dir_(spark_dir_ + "/boxart") {
    const char* base = std::getenv("SPARK_ART_BASE");  // tests point this at local files
    base_url_ = base && *base ? base : "https://thumbnails.libretro.com";
    github_ = !(base && *base);
    ss_ = std::make_unique<ScreenScraper>(spark_dir_);
    load_missing();
    dec_thread_ = std::thread([this] { decode_loop(); });
}

BoxArt::~BoxArt() {
    stop_downloads();
    {
        std::lock_guard<std::mutex> l(dec_mu_);
        dec_stop_ = true;
    }
    dec_cv_.notify_all();
    if (dec_thread_.joinable()) dec_thread_.join();
    clear_cache();
}

void BoxArt::load_missing() {
    // Before the GitHub copy was used, failures were kept in missing.txt;
    // start that list again.
    std::remove((art_dir_ + "/missing.txt").c_str());
    std::ifstream f(art_dir_ + "/not-found.txt");
    std::string line;
    while (std::getline(f, line))
        if (!line.empty()) missing_set_.insert(line);
    std::ifstream f2(art_dir_ + "/screenscraper-not-found.txt");
    while (std::getline(f2, line))
        if (!line.empty()) ss_missing_set_.insert(line);
}

std::string BoxArt::key_for(const Game& g) const {
    return Library::systems()[g.system].id + "/" + libretro_name(stem_of(g.path));
}

// The libretro collection is on GitHub too (one repository per system,
// spaces as _), served by a fast CDN; libretro's own server is the fallback.
std::string BoxArt::url_for(const std::string& system_id, const std::string& name) const {
    std::string sys = libretro_system(system_id);
    if (github_) {
        std::string repo = sys;
        for (char& c : repo)
            if (c == ' ') c = '_';
        return "https://raw.githubusercontent.com/libretro-thumbnails/" + url_encode(repo) +
               "/master/Named_Boxarts/" + url_encode(name) + ".png";
    }
    return base_url_ + "/" + url_encode(sys) + "/Named_Boxarts/" + url_encode(name) + ".png";
}

std::string BoxArt::file_for(const Game& g) const { return art_dir_ + "/" + key_for(g) + ".png"; }

void BoxArt::start_downloads(const std::vector<const Game*>& games) {
    stop_downloads();
    ss_->load_account();
    bool ss_on = ss_->state() == ScreenScraper::State::Checking;
    std::deque<Job> jobs;
    std::set<std::string> seen;
    for (const Game* g : games) {
        const std::string& sid = Library::systems()[g->system].id;
        if (!libretro_system(sid)) continue;
        std::string key = key_for(*g);
        if (!seen.insert(key).second || is_file(art_dir_ + "/" + key + ".png")) continue;
        bool skip_libretro = missing_set_.count(key) > 0;
        if (skip_libretro && (!ss_on || ss_missing_set_.count(key) || !ScreenScraper::system_number(sid))) continue;
        Job j;
        j.game = *g;
        j.skip_libretro = skip_libretro;
        j.system_id = sid;
        j.dir = art_dir_ + "/" + sid;
        j.stem = libretro_name(stem_of(g->path));
        j.names.push_back(j.stem);
        // "Name (USA) (Rev 1)" -> also try "Name (USA)".
        size_t p1 = j.stem.find(" (");
        size_t p2 = p1 == std::string::npos ? p1 : j.stem.find(')', p1);
        if (p2 != std::string::npos && p2 + 1 < j.stem.size()) j.names.push_back(j.stem.substr(0, p2 + 1));
        // "The Legend of Zelda (USA)" -> libretro's "Legend of Zelda, The (USA)".
        if (j.stem.compare(0, 4, "The ") == 0) {
            size_t end = p1 == std::string::npos ? j.stem.size() : p1;
            std::string moved = j.stem.substr(4, end - 4) + ", The";
            j.names.push_back(moved + j.stem.substr(end));
            if (p2 != std::string::npos && p2 + 1 < j.stem.size()) j.names.push_back(moved + j.stem.substr(end, p2 + 1 - end));
        }
        jobs.push_back(std::move(j));
    }
    std::fprintf(stderr, "spark: box art: %d to download\n", int(jobs.size()));
    if (jobs.empty()) return;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        jobs_ = std::move(jobs);
    }
    dl_stop_ = false;
    offline_ = false;
    downloading_ = true;
    mkdir(art_dir_.c_str(), 0755);
    dl_thread_ = std::thread([this] { download_loop(); });
}

void BoxArt::stop_downloads() {
    dl_stop_ = true;
    if (int pid = curl_pid_) kill(pid, SIGTERM);  // don't wait for a slow download
    dl_cv_.notify_all();
    if (dl_thread_.joinable()) dl_thread_.join();
    downloading_ = false;
}

// Runs curl (it's on every MiSTer). Returns curl's exit code, or -1 if it
// couldn't be started.
int BoxArt::fetch(const std::string& url, const std::string& dest, bool insecure, int* http) {
    std::vector<std::string> args = {"curl", http ? "-sL" : "-sfL", "--connect-timeout", "8", "--max-time", "30",
                                     "-o",   dest};
    if (insecure) args.push_back("-k");
    std::string code_file = dest + ".http";
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (http) {
        *http = 0;
        args.push_back("-w");
        args.push_back("%{http_code}");
        posix_spawn_file_actions_addopen(&fa, 1, code_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    }
    args.push_back(url);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    pid_t pid;
    int sp = posix_spawnp(&pid, "curl", &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (sp != 0) return -1;
    curl_pid_ = pid;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    curl_pid_ = 0;
    if (http) {
        std::ifstream f(code_file);
        f >> *http;
        std::remove(code_file.c_str());
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool BoxArt::try_screenscraper(const Job& job, const std::string& tmp, const std::string& dest) {
    auto get = [&](const std::string& url, const std::string& to, int* http) {
        int rc = fetch(url, to, insecure_, http);
        if ((rc == 60 || rc == 77) && !insecure_) {
            insecure_ = true;
            rc = fetch(url, to, true, http);
        }
        return rc;
    };
    std::string media;
    std::string key = job.system_id + "/" + job.stem;
    switch (ss_->find_box(get, tmp, job.system_id, job.game, &media)) {
        case ScreenScraper::Find::Stop: return false;
        case ScreenScraper::Find::NotFound:
            std::ofstream(art_dir_ + "/screenscraper-not-found.txt", std::ios::app) << key << "\n";
            {
                std::lock_guard<std::mutex> l(dl_mu_);
                ss_missing_set_.insert(key);
            }
            return false;
        case ScreenScraper::Find::Found: break;
    }
    int http = 0;
    int rc = get(media, tmp, &http);
    if (rc == 0 && http == 200 && is_file(tmp) && looks_like_image(tmp) && std::rename(tmp.c_str(), dest.c_str()) == 0) {
        ++ss_downloaded_;
        return true;
    }
    std::fprintf(stderr, "spark: screenscraper: picture download failed (curl %d, HTTP %d)\n", rc, http);
    std::remove(tmp.c_str());
    return false;
}

void BoxArt::download_loop() {
    int net_failures = 0;
    if (ss_->state() == ScreenScraper::State::Checking) {
        auto get = [&](const std::string& url, const std::string& to, int* http) {
            int rc = fetch(url, to, insecure_, http);
            if ((rc == 60 || rc == 77) && !insecure_) {
                insecure_ = true;
                rc = fetch(url, to, true, http);
            }
            return rc;
        };
        ss_->check_login(get, art_dir_ + "/login.part");
        changed_ = true;
    }
    while (!dl_stop_) {
        if (paused_) {
            std::unique_lock<std::mutex> l(dl_mu_);
            dl_cv_.wait_for(l, std::chrono::milliseconds(500));
            continue;
        }
        Job job;
        {
            std::lock_guard<std::mutex> l(dl_mu_);
            if (jobs_.empty()) break;
            job = std::move(jobs_.front());
            jobs_.pop_front();
            current_ = job.game.title;
        }
        mkdir(job.dir.c_str(), 0755);
        std::string dest = job.dir + "/" + job.stem + ".png";
        std::string tmp = dest + ".part";
        bool got = false, not_found = true;
        for (size_t i = 0; i < job.names.size() && !dl_stop_ && !job.skip_libretro; ++i) {
            std::string url = url_for(job.system_id, job.names[i]);
            int rc = fetch(url, tmp, insecure_);
            if ((rc == 60 || rc == 77) && !insecure_) {
                // No usable certificates on this MiSTer: these are only
                // pictures, so fetch them without checking.
                std::fprintf(stderr, "spark: box art: certificates not usable (curl %d); not checking them\n", rc);
                insecure_ = true;
                rc = fetch(url, tmp, true);
            }
            if (rc != 0 && rc != 22 && github_) {
                std::fprintf(stderr, "spark: box art: GitHub copy failed (curl %d), trying libretro's server\n", rc);
                github_ = false;
                url = url_for(job.system_id, job.names[i]);
                rc = fetch(url, tmp, insecure_);
            }
            if (logged_ < 5) {  // the first few tries, so a log shows what's happening
                ++logged_;
                std::fprintf(stderr, "spark: box art: %s -> curl %d\n", url.c_str(), rc);
            }
            if (rc != 0 && rc != 22) last_error_ = rc;
            if (rc == 0 && is_file(tmp) && looks_like_image(tmp) && std::rename(tmp.c_str(), dest.c_str()) == 0) {
                got = true;
                break;
            }
            if (rc == 0 && github_) {
                // GitHub's copy keeps some covers as links ("Game (USA).png"):
                // raw files give the link's target name instead of a picture.
                std::ifstream f(tmp);
                std::string target((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                if (target.size() > 4 && target.size() < 300 && target.compare(target.size() - 4, 4, ".png") == 0 &&
                    target.find('/') == std::string::npos && target.find('\n') == std::string::npos) {
                    std::string name = target.substr(0, target.size() - 4);
                    if (std::find(job.names.begin(), job.names.end(), name) == job.names.end())
                        job.names.insert(job.names.begin() + long(i) + 1, name);
                    std::remove(tmp.c_str());
                    continue;
                }
            }
            if (rc == 0) {  // got a file, but not a picture (or couldn't save it): treat as not there
                std::fprintf(stderr, "spark: box art: %s was not a picture\n", url.c_str());
                std::remove(tmp.c_str());
                continue;
            }
            std::remove(tmp.c_str());
            if (rc == 22) continue;  // HTTP error, almost always 404: try the next name
            not_found = false;
            if (rc == -1) {
                std::fprintf(stderr, "spark: box art: curl not found; no downloads\n");
                net_failures = 99;
            } else {
                std::fprintf(stderr, "spark: box art: download failed (curl %d)\n", rc);
                ++net_failures;
            }
            break;
        }
        bool libretro_missing = !got && not_found && !job.skip_libretro;
        if (!got && not_found && !dl_stop_ && ss_->usable()) got = try_screenscraper(job, tmp, dest);
        if (got) {
            net_failures = 0;
            ++downloaded_;
            std::lock_guard<std::mutex> l(dl_mu_);
            fresh_.push_back(job.system_id + "/" + job.stem);
            changed_ = true;
        }
        if (libretro_missing && !dl_stop_) {
            if (!got) ++missing_;
            std::string key = job.system_id + "/" + job.stem;
            std::ofstream(art_dir_ + "/not-found.txt", std::ios::app) << key << "\n";
            std::lock_guard<std::mutex> l(dl_mu_);
            missing_set_.insert(key);
        }
        if (net_failures >= 3) {
            std::fprintf(stderr, "spark: box art: no network, stopping downloads until Spark restarts\n");
            offline_ = true;
            changed_ = true;
            break;
        }
    }
    std::fprintf(stderr, "spark: box art: %d downloaded, %d not in the collection\n", int(downloaded_),
                 int(missing_));
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        current_.clear();
    }
    downloading_ = false;
    changed_ = true;
}

void BoxArt::decode_loop() {
    for (;;) {
        std::pair<std::string, std::string> req;
        {
            std::unique_lock<std::mutex> l(dec_mu_);
            dec_cv_.wait(l, [&] { return dec_stop_ || !dec_queue_.empty(); });
            if (dec_stop_) return;
            req = std::move(dec_queue_.back());  // newest first: what's on screen now
            dec_queue_.pop_back();
        }
        Decoded d;
        d.key = req.first;
        int w = 0, h = 0, n = 0;
        unsigned char* px = is_file(req.second) ? stbi_load(req.second.c_str(), &w, &h, &n, 4) : nullptr;
        if (px && w > 0 && h > 0) {
            // Shrink to fit kMaxW x kMaxH, averaging the pixels each one covers.
            double s = std::min(1.0, std::min(double(kMaxW) / w, double(kMaxH) / h));
            int dw = std::max(1, int(w * s + 0.5)), dh = std::max(1, int(h * s + 0.5));
            d.w = dw;
            d.h = dh;
            d.pixels.resize(size_t(dw) * dh);
            for (int y = 0; y < dh; ++y) {
                int y0 = y * h / dh, y1 = std::max(y0 + 1, (y + 1) * h / dh);
                for (int x = 0; x < dw; ++x) {
                    int x0 = x * w / dw, x1 = std::max(x0 + 1, (x + 1) * w / dw);
                    unsigned r = 0, g = 0, b = 0, a = 0, c = 0;
                    for (int yy = y0; yy < y1; ++yy)
                        for (int xx = x0; xx < x1; ++xx) {
                            const unsigned char* p = px + (size_t(yy) * w + xx) * 4;
                            r += p[0]; g += p[1]; b += p[2]; a += p[3]; ++c;
                        }
                    d.pixels[size_t(y) * dw + x] = (a / c) << 24 | (r / c) << 16 | (g / c) << 8 | (b / c);
                }
            }
        }
        if (px) stbi_image_free(px);
        std::lock_guard<std::mutex> l(dec_mu_);
        decoded_.push_back(std::move(d));
        changed_ = true;
    }
}

const ArtImage* BoxArt::get(SDL_Renderer* ren, const Game& g) {
    (void)ren;
    std::string key = key_for(g);
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        lru_.remove(key);
        lru_.push_front(key);
        return it->second.tex ? &it->second : nullptr;
    }
    if (pending_.insert(key).second) {
        std::lock_guard<std::mutex> l(dec_mu_);
        dec_queue_.emplace_back(key, file_for(g));
        if (dec_queue_.size() > 24) dec_queue_.pop_front();  // scrolled past: forget the oldest
        dec_cv_.notify_one();
    }
    return nullptr;
}

bool BoxArt::take_changes(SDL_Renderer* ren) {
    if (!changed_.exchange(false)) return false;
    std::vector<Decoded> done;
    {
        std::lock_guard<std::mutex> l(dec_mu_);
        done.swap(decoded_);
        // Requests dropped from the queue can be asked for again.
        std::set<std::string> queued;
        for (auto& q : dec_queue_) queued.insert(q.first);
        for (auto p = pending_.begin(); p != pending_.end();)
            p = queued.count(*p) ? std::next(p) : pending_.erase(p);
    }
    for (Decoded& d : done) {
        pending_.erase(d.key);
        ArtImage img;
        if (!d.pixels.empty()) {
            img.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, d.w, d.h);
            if (img.tex) {
                SDL_UpdateTexture(img.tex, nullptr, d.pixels.data(), d.w * 4);
                SDL_SetTextureBlendMode(img.tex, SDL_BLENDMODE_BLEND);
                img.w = d.w;
                img.h = d.h;
            }
        }
        auto old = cache_.find(d.key);
        if (old != cache_.end() && old->second.tex) SDL_DestroyTexture(old->second.tex);
        cache_[d.key] = img;
        lru_.remove(d.key);
        lru_.push_front(d.key);
    }
    // Newly downloaded: forget "no art" so it's looked for again.
    std::vector<std::string> fresh;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        fresh.swap(fresh_);
    }
    for (auto& k : fresh) {
        auto c = cache_.find(k);
        if (c != cache_.end() && !c->second.tex) {
            cache_.erase(c);
            lru_.remove(k);
        }
    }
    while (lru_.size() > kMaxTextures) {
        auto c = cache_.find(lru_.back());
        if (c != cache_.end()) {
            if (c->second.tex) SDL_DestroyTexture(c->second.tex);
            cache_.erase(c);
        }
        lru_.pop_back();
    }
    return true;
}

void BoxArt::clear_cache() {
    for (auto& kv : cache_)
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    cache_.clear();
    lru_.clear();
    pending_.clear();
}

}  // namespace spark
