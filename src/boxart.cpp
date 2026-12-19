#include <algorithm>
// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "boxart.h"
#include "net.h"

#include "artcompose.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 4096  // a broken or fake picture can't ask for gigabytes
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
#include <ctime>
#include <dirent.h>
#include <fstream>

extern char** environ;

namespace spark {

namespace {

constexpr int kMaxW = 200, kMaxH = 260;  // art is shrunk to fit this
constexpr size_t kMaxTextures = 64;
constexpr int kComposedW = 256, kComposedH = 192;  // composed art (4:3)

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

std::string url_decode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += char(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string html_unescape(std::string s) {
    static const char* const ents[][2] = {{"&amp;", "&"}, {"&#39;", "'"}, {"&#x27;", "'"}, {"&quot;", "\""},
                                          {"&lt;", "<"},   {"&gt;", ">"}};
    for (auto& e : ents) {
        size_t p = 0;
        while ((p = s.find(e[0], p)) != std::string::npos) {
            s.replace(p, std::strlen(e[0]), e[1]);
            p += std::strlen(e[1]);
        }
    }
    return s;
}

// The JSON string starting at s[i] (the opening quote); i ends after it.
std::string json_string(const std::string& s, size_t& i) {
    std::string out;
    if (i >= s.size() || s[i] != '"') return out;
    for (++i; i < s.size() && s[i] != '"'; ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        char e = s[++i];
        if (e == 'n') out += '\n';
        else if (e == 't') out += '\t';
        else if (e == 'u' && i + 4 < s.size()) {
            unsigned cp = unsigned(std::stoul(s.substr(i + 1, 4), nullptr, 16));
            i += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < s.size() && s[i + 1] == '\\' && s[i + 2] == 'u') {
                unsigned lo = unsigned(std::stoul(s.substr(i + 3, 4), nullptr, 16));
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 6;
            }
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) out += char(0xC0 | cp >> 6), out += char(0x80 | (cp & 63));
            else if (cp < 0x10000) out += char(0xE0 | cp >> 12), out += char(0x80 | (cp >> 6 & 63)), out += char(0x80 | (cp & 63));
            else out += char(0xF0 | cp >> 18), out += char(0x80 | (cp >> 12 & 63)), out += char(0x80 | (cp >> 6 & 63)), out += char(0x80 | (cp & 63));
        } else {
            out += e;
        }
    }
    ++i;
    return out;
}

// A GitHub tree: each entry's path and sha.
std::vector<std::pair<std::string, std::string>> tree_entries(const std::string& s) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t p = 0;
    while ((p = s.find("\"path\"", p)) != std::string::npos) {
        p = s.find('"', s.find(':', p + 6));
        if (p == std::string::npos) break;
        std::string path = json_string(s, p);
        std::string sha;
        size_t q = s.find("\"sha\"", p), next = s.find("\"path\"", p);
        if (q != std::string::npos && (next == std::string::npos || q < next)) {
            q = s.find('"', s.find(':', q + 5));
            if (q != std::string::npos) sha = json_string(s, q);
        }
        out.emplace_back(std::move(path), std::move(sha));
    }
    return out;
}

std::string read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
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
    const char* api = std::getenv("SPARK_INDEX_API");  // tests: a local copy of GitHub's answers
    api_base_ = api && *api ? api : "https://api.github.com";
    ss_ = std::make_unique<ScreenScraper>(spark_dir_);
    load_missing();
    dec_thread_ = std::thread([this] { decode_loop(); });
}

BoxArt::~BoxArt() {
    stop_downloads();
    {
        std::lock_guard<std::mutex> l(finder_mu_);
        finder_stop_ = true;
        finder_tasks_.clear();
    }
    finder_cv_.notify_all();
    if (int pid = finder_pid_) kill(pid, SIGTERM);
    if (finder_thread_.joinable()) finder_thread_.join();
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
    std::ifstream f3(art_dir_ + "/guess-tried.txt");
    while (std::getline(f3, line))
        if (!line.empty()) guess_tried_.insert(line);
    std::ifstream f5(art_dir_ + "/cart-tried.txt");
    while (std::getline(f5, line))
        if (!line.empty()) cart_tried_.insert(line);
    std::ifstream f6(art_dir_ + "/last-round.txt");
    if (std::getline(f6, line)) {
        last_when_ = std::atol(line.c_str());
        if (!std::getline(f6, last_stopped_)) last_stopped_.clear();
    }
    // Where each picture came from: older records first, sources.txt last.
    for (const char* name : {"/guessed.txt", "/picked.txt", "/sources.txt"}) {
        std::ifstream fs(art_dir_ + name);
        while (std::getline(fs, line)) {
            size_t t = line.find('\t');
            if (t == std::string::npos || t == 0) continue;
            std::string src = name[1] == 'g' ? "guess" : name[1] == 'p' ? (line.compare(t + 1, std::string::npos, "(own picture)") == 0 ? "upload" : "pick")
                                                         : line.substr(t + 1);
            sources_[line.substr(0, t)] = src;
        }
    }
    std::ifstream f4(art_dir_ + "/cleared.txt");
    while (std::getline(f4, line))
        if (!line.empty()) cleared_.insert(line);
    // Pictures fetched only to preview a suggestion.
    std::string pv = art_dir_ + "/.preview";
    if (DIR* d = opendir(pv.c_str())) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.') std::remove((pv + "/" + e->d_name).c_str());
        closedir(d);
    }
}

std::string BoxArt::key_for(const Game& g) const {
    return Library::systems()[g.system].id + "/" + libretro_name(stem_of(g.path));
}

std::string BoxArt::key_of(const std::string& system_id, const std::string& path) {
    return system_id + "/" + libretro_name(stem_of(path));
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

std::string BoxArt::public_url(const Game& g) const {
    struct stat st;
    if (stat(file_for(g).c_str(), &st) != 0) return "";
    const char* sys = libretro_system(Library::systems()[g.system].id);
    if (!sys || !*sys) return "";
    std::string repo = sys;
    for (char& c : repo)
        if (c == ' ') c = '_';
    return "https://raw.githubusercontent.com/libretro-thumbnails/" + url_encode(repo) + "/master/Named_Boxarts/" +
           url_encode(libretro_name(stem_of(g.path))) + ".png";
}

void BoxArt::start_downloads(const std::vector<const Game*>& games) {
    stop_downloads();
    ss_->load_account();
    bool ss_on = use_ss_ && ss_->state() == ScreenScraper::State::Checking;
    const bool use_lr = use_libretro_;
    std::deque<Job> jobs, replace;
    std::set<std::string> seen;
    std::vector<std::pair<std::string, std::string>> guess_games;
    std::vector<std::pair<std::string, Game>> cart_games;
    for (const Game* g : games) {
        const std::string& sid = Library::systems()[g->system].id;
        if (!libretro_system(sid)) continue;
        std::string key = key_for(*g);
        if (!seen.insert(key).second) continue;
        if (ss_on && ScreenScraper::system_number(sid) && !artcompose::support_for(sid).empty()) {
            std::lock_guard<std::mutex> l(dl_mu_);
            if (!cart_tried_.count(key) && !cleared_.count(key)) cart_games.emplace_back(key, *g);
        }
        bool replacing = false;
        if (is_file(art_dir_ + "/" + key + ".png")) {
            // libretro switched off: its covers (and best guesses) give way to ScreenScraper's.
            if (use_lr || !ss_on || !ScreenScraper::system_number(sid)) continue;
            std::lock_guard<std::mutex> l(dl_mu_);
            std::string src = raw_source(key);
            if ((src != "libretro" && src != "guess") || ss_missing_set_.count(key)) continue;
            replacing = true;
        }
        if (!replacing) {
            std::lock_guard<std::mutex> l(dl_mu_);
            if (cleared_.count(key)) continue;
            if (use_lr && !guess_tried_.count(key)) guess_games.emplace_back(sid, g->path);
        }
        bool skip_libretro = replacing || !use_lr || missing_set_.count(key) > 0;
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
        (replacing ? replace : jobs).push_back(std::move(j));
    }
    std::fprintf(stderr, "spark: box art: %d to download\n", int(jobs.size()));
    if (!replace.empty())
        std::fprintf(stderr, "spark: box art: libretro is off; replacing %d of its covers with ScreenScraper's\n",
                     int(replace.size()));
    for (auto& j : replace) jobs.push_back(std::move(j));  // missing ones first
    run_done_ = 0;
    run_total_ = int(jobs.size() + cart_games.size());
    {
        std::lock_guard<std::mutex> l(rate_mu_);
        rate_.clear();
    }
    if (!cart_games.empty())
        std::fprintf(stderr, "spark: cartridge pictures: %d games to ask ScreenScraper about\n", int(cart_games.size()));
    if (jobs.empty() && (!guessing_ || guess_games.empty()) && cart_games.empty()) return;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        jobs_ = std::move(jobs);
        guess_games_ = std::move(guess_games);
        cart_games_ = std::move(cart_games);
    }
    dl_stop_ = false;
    offline_ = false;
    downloading_ = true;
    mkdir(art_dir_.c_str(), 0755);
    dl_thread_ = std::thread([this] { download_loop(); });
}

void BoxArt::forget_missing() {
    // Only games still without box art are asked about again. Games that
    // have it keep what's known about them (including which ones were
    // already asked for a cartridge picture), so pressing it again doesn't
    // start every game over.
    stop_downloads();
    std::lock_guard<std::mutex> l(dl_mu_);
    auto keep_with_art = [&](std::set<std::string>& keys, const char* file) {
        for (auto it = keys.begin(); it != keys.end();)
            it = is_file(art_dir_ + "/" + *it + ".png") ? std::next(it) : keys.erase(it);
        std::string path = art_dir_ + file, tmp = path + ".new";
        {
            std::ofstream out(tmp, std::ios::trunc);
            for (const std::string& k : keys) out << k << "\n";
        }
        std::rename(tmp.c_str(), path.c_str());
    };
    keep_with_art(missing_set_, "/not-found.txt");
    keep_with_art(ss_missing_set_, "/screenscraper-not-found.txt");
    keep_with_art(guess_tried_, "/guess-tried.txt");
    missing_ = 0;
    offline_ = false;
}

int BoxArt::waiting_secs() const {
    long end = wait_end_;
    if (!end) return 0;
    long now = long(std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
    return int(std::max(1L, end - now));
}

void BoxArt::last_round(long* when, std::string* stopped) const {
    std::lock_guard<std::mutex> l(dl_mu_);
    *when = last_when_;
    *stopped = last_stopped_;
}

void BoxArt::note_stop(const std::string& why) {
    std::lock_guard<std::mutex> l(dl_mu_);
    if (stop_reason_.empty()) stop_reason_ = why;
}

bool BoxArt::ensure_ss(int* waits) {
    static const int kDelays[] = {30, 60, 120, 300, 600, 900, 900, 900};  // about an hour in all
    constexpr int kTries = int(sizeof(kDelays) / sizeof(kDelays[0]));
    auto get = [&](const std::string& url, const std::string& to, int* http) { return fetch(url, to, false, http); };
    while (!dl_stop_) {
        if (ss_->state() == ScreenScraper::State::Checking) ss_->check_login(get, art_dir_ + "/login.part");
        if (ss_->usable()) return true;
        if (!ss_->worth_waiting()) {
            if (ss_->state() == ScreenScraper::State::Quota) note_stop("ScreenScraper's lookups for today are used up");
            return false;
        }
        if (*waits >= kTries) {
            note_stop("ScreenScraper stopped answering");
            return false;
        }
        int secs = kDelays[(*waits)++];
        if (const char* t = std::getenv("SPARK_SS_WAIT")) secs = std::max(1, std::atoi(t));  // tests
        std::fprintf(stderr, "spark: screenscraper: busy or out of reach (%s); trying again in %d s\n",
                     ss_->detail().c_str(), secs);
        long now = long(std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count());
        wait_end_ = now + secs;
        changed_ = true;
        {
            std::unique_lock<std::mutex> l(dl_mu_);
            dl_cv_.wait_for(l, std::chrono::seconds(secs), [&] { return dl_stop_.load(); });
        }
        wait_end_ = 0;
        changed_ = true;
        if (dl_stop_) return false;
        ss_->retry();
    }
    return false;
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
int BoxArt::fetch(const std::string& url, const std::string& dest, bool insecure, int* http, std::atomic<int>* pid_slot) {
    if (!pid_slot) pid_slot = &curl_pid_;
    std::vector<std::string> args = {"curl", http ? "-sL" : "-sfL", "--connect-timeout", "8", "--max-time", "30",
                                     "-o",   dest};
    add_tls_args(args, insecure);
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
    int sp;
    {
        std::lock_guard<std::mutex> env(env_lock());
        sp = posix_spawnp(&pid, "curl", &fa, nullptr, argv.data(), environ);
    }
    posix_spawn_file_actions_destroy(&fa);
    if (sp != 0) return -1;
    *pid_slot = pid;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    *pid_slot = 0;
    if (http) {
        std::ifstream f(code_file);
        f >> *http;
        std::remove(code_file.c_str());
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool BoxArt::try_screenscraper(const Job& job, const std::string& tmp, const std::string& dest) {
    // ScreenScraper requests carry the account and developer passwords,
    // so they never go without the certificate check.
    auto get = [&](const std::string& url, const std::string& to, int* http) {
        return fetch(url, to, false, http);
    };
    std::string key = job.system_id + "/" + job.stem;
    ScreenScraper::Media m;
    ScreenScraper::Find f = ss_->lookup(get, tmp, job.system_id, job.game, &m);
    if (f == ScreenScraper::Find::Found && m.box.empty()) f = ScreenScraper::Find::NotFound;
    if (f != ScreenScraper::Find::Stop && !artcompose::support_for(job.system_id).empty()) {
        save_carts(m, key, get, tmp);
        std::lock_guard<std::mutex> l(dl_mu_);
        if (cart_tried_.insert(key).second) std::ofstream(art_dir_ + "/cart-tried.txt", std::ios::app) << key << "\n";
    }
    const std::string& media = m.box;
    switch (f) {
        case ScreenScraper::Find::Stop: return false;
        case ScreenScraper::Find::NotFound:
            std::ofstream(art_dir_ + "/screenscraper-not-found.txt", std::ios::app) << key << "\n";
            {
                std::lock_guard<std::mutex> l(dl_mu_);
                ss_missing_set_.insert(key);
            }
            return false;
        case ScreenScraper::Find::Found: ss_->note_found(); break;
    }
    int http = 0;
    int rc = get(media, tmp, &http);
    if (rc == 0 && http == 200 && is_file(tmp) && looks_like_image(tmp) && std::rename(tmp.c_str(), dest.c_str()) == 0) {
        ++ss_downloaded_;
        set_source(key, "screenscraper");
        return true;
    }
    std::fprintf(stderr, "spark: screenscraper: picture download failed (curl %d, HTTP %d)\n", rc, http);
    std::remove(tmp.c_str());
    return false;
}

void BoxArt::download_loop() {
    int net_failures = 0, ss_waits = 0;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        stop_reason_.clear();
    }
    if (ss_->state() == ScreenScraper::State::Checking) {
        // ScreenScraper requests carry the account and developer passwords,
        // so they never go without the certificate check.
        auto get = [&](const std::string& url, const std::string& to, int* http) {
            return fetch(url, to, false, http);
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
        phase_ = job.skip_libretro ? 1 : 0;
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
                set_source(job.system_id + "/" + job.stem, "libretro");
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
        if (!got && not_found && !dl_stop_ && use_ss_ && ss_->state() != ScreenScraper::State::NotSetUp &&
            ss_->state() != ScreenScraper::State::NoDevKey) {
            phase_ = 1;
            if (ensure_ss(&ss_waits)) {
                got = try_screenscraper(job, tmp, dest);
                if (!got && !ss_->usable() && !dl_stop_ && ss_->worth_waiting()) {
                    // It stopped answering in the middle of this game: ask
                    // again after waiting (not libretro: it doesn't have it).
                    if (libretro_missing) {
                        std::string key = job.system_id + "/" + job.stem;
                        std::ofstream(art_dir_ + "/not-found.txt", std::ios::app) << key << "\n";
                        std::lock_guard<std::mutex> l(dl_mu_);
                        missing_set_.insert(key);
                    }
                    job.skip_libretro = true;
                    std::lock_guard<std::mutex> l(dl_mu_);
                    jobs_.push_front(std::move(job));
                    continue;
                }
                if (ss_->usable()) ss_waits = 0;
            }
        }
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
        note_done();
        if (net_failures >= 3) {
            std::fprintf(stderr, "spark: box art: no network, stopping downloads until Spark restarts or Find missing box art is used\n");
            note_stop("the internet couldn\xE2\x80\x99t be reached");
            offline_ = true;
            changed_ = true;
            break;
        }
    }
    if (guessing_ && use_libretro_ && !dl_stop_ && net_failures < 3) run_guesses(&net_failures);
    if (use_ss_ && !dl_stop_ && net_failures < 3) run_carts(&net_failures);
    std::fprintf(stderr, "spark: box art: %d downloaded, %d not in the collection, %d best guesses\n",
                 int(downloaded_), int(missing_), int(guessed_));
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        current_.clear();
        if (!dl_stop_) {
            // Remember how this round ended, for Settings (and the next start).
            last_when_ = long(std::time(nullptr));
            last_stopped_ = stop_reason_;
            std::ofstream(art_dir_ + "/last-round.txt", std::ios::trunc) << last_when_ << "\n" << last_stopped_ << "\n";
            if (stop_reason_.empty()) std::fprintf(stderr, "spark: box art: finished; every game has been checked\n");
            else std::fprintf(stderr, "spark: box art: stopped early: %s\n", stop_reason_.c_str());
        }
    }
    downloading_ = false;
    changed_ = true;
}

std::string BoxArt::cart_file(const std::string& key) const {
    size_t s = key.find('/');
    return s == std::string::npos ? "" : art_dir_ + "/" + key.substr(0, s) + "/carts/" + key.substr(s + 1) + ".png";
}

std::string BoxArt::label_file(const std::string& key) const {
    size_t s = key.find('/');
    return s == std::string::npos ? "" : art_dir_ + "/" + key.substr(0, s) + "/labels/" + key.substr(s + 1) + ".png";
}

void BoxArt::save_carts(const ScreenScraper::Media& m, const std::string& key, const ScreenScraper::Fetch& get,
                        const std::string& tmp) {
    // The photo of the real thing is best; the label scan goes on Spark's
    // drawn cartridge when there's no photo.
    bool got = false;
    for (int which = 0; which < 2 && !got; ++which) {
        const std::string& url = which == 0 ? m.cart : m.label;
        if (url.empty()) continue;
        std::string dest = which == 0 ? cart_file(key) : label_file(key);
        mkdir(dest.substr(0, dest.find_last_of('/')).c_str(), 0755);
        int http = 0;
        int rc = get(url, tmp, &http);
        if (rc == 0 && http == 200 && is_file(tmp) && looks_like_image(tmp) && std::rename(tmp.c_str(), dest.c_str()) == 0) {
            got = true;
            ++carts_;
            std::fprintf(stderr, "spark: cartridge pictures: %s for %s\n", which == 0 ? "photo" : "label", key.c_str());
        } else {
            std::fprintf(stderr, "spark: cartridge pictures: download failed for %s (curl %d, HTTP %d)\n", key.c_str(), rc,
                         http);
            std::remove(tmp.c_str());
        }
    }
    if (got) {
        std::lock_guard<std::mutex> l(dl_mu_);
        fresh_.push_back(key);
        changed_ = true;
    }
}

void BoxArt::run_carts(int* net_failures) {
    // Games that already have box art (from libretro, a guess or an upload)
    // can still get their real cartridge: one lookup each, once.
    std::vector<std::pair<std::string, Game>> games;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        games.swap(cart_games_);
    }
    if (games.empty()) return;
    int waits = 0;
    if (!ensure_ss(&waits)) {
        std::fprintf(stderr, "spark: cartridge pictures: ScreenScraper can't be used now; they wait for next time\n");
        return;
    }
    // ScreenScraper requests carry the account and developer passwords,
    // so they never go without the certificate check.
    auto get = [&](const std::string& url, const std::string& to, int* http) {
        return fetch(url, to, false, http);
    };
    int asked = 0;
    for (size_t i = 0; i < games.size(); ++i) {
        const std::string& key = games[i].first;
        const Game& g = games[i].second;
        if (dl_stop_) break;
        while (paused_ && !dl_stop_) {
            std::unique_lock<std::mutex> l(dl_mu_);
            dl_cv_.wait_for(l, std::chrono::milliseconds(500));
        }
        if (dl_stop_) break;
        {
            std::lock_guard<std::mutex> l(dl_mu_);
            if (cart_tried_.count(key)) {  // asked while fetching its box
                note_done();
                continue;
            }
        }
        if (!is_file(art_dir_ + "/" + key + ".png") || is_file(cart_file(key)) || is_file(label_file(key))) {
            note_done();
            continue;
        }
        {
            std::lock_guard<std::mutex> l(dl_mu_);
            current_ = g.title;
        }
        phase_ = 3;
        changed_ = true;
        std::string tmp = art_dir_ + "/cart.part";
        ScreenScraper::Media m;
        const std::string& sid = Library::systems()[g.system].id;
        ScreenScraper::Find f = ss_->lookup(get, tmp, sid, g, &m);
        if (f == ScreenScraper::Find::Stop) {
            if (ensure_ss(&waits)) {
                --i;  // the same game again
                continue;
            }
            std::fprintf(stderr, "spark: cartridge pictures: ScreenScraper stopped answering; the rest wait for next time\n");
            break;
        }
        waits = 0;
        ++asked;
        note_done();
        if (f == ScreenScraper::Find::Found) save_carts(m, key, get, tmp);
        std::lock_guard<std::mutex> l(dl_mu_);
        cart_tried_.insert(key);
        std::ofstream(art_dir_ + "/cart-tried.txt", std::ios::app) << key << "\n";
    }
    (void)net_failures;
    std::fprintf(stderr, "spark: cartridge pictures: asked about %d games, %d pictures\n", asked, int(carts_));
}

void BoxArt::decode_loop() {
    for (;;) {
        DecReq req;
        {
            std::unique_lock<std::mutex> l(dec_mu_);
            dec_cv_.wait(l, [&] { return dec_stop_ || !dec_queue_.empty(); });
            if (dec_stop_) return;
            req = std::move(dec_queue_.back());  // newest first: what's on screen now
            dec_queue_.pop_back();
        }
        Decoded d;
        d.key = req.key;
        d.composed = req.composed;
        int w = 0, h = 0, n = 0;
        unsigned char* px = is_file(req.file) ? stbi_load(req.file.c_str(), &w, &h, &n, 4) : nullptr;
        if (px && w > 0 && h > 0 && req.backdrop) {
            // Average the cover into 8x6 blocks, then spread those smoothly
            // over 160x120, darkened: a soft glow of the cover's colours.
            constexpr int GW = 8, GH = 6, BW = 160, BH = 120;
            float grid[GH][GW][3];
            for (int gy = 0; gy < GH; ++gy)
                for (int gx = 0; gx < GW; ++gx) {
                    int x0 = gx * w / GW, x1 = std::max(x0 + 1, (gx + 1) * w / GW);
                    int y0 = gy * h / GH, y1 = std::max(y0 + 1, (gy + 1) * h / GH);
                    double acc[3] = {0, 0, 0};
                    long c = 0;
                    for (int yy = y0; yy < y1; yy += 2)
                        for (int xx = x0; xx < x1; xx += 2, ++c)
                            for (int k = 0; k < 3; ++k) acc[k] += px[(size_t(yy) * w + xx) * 4 + k];
                    for (int k = 0; k < 3; ++k) grid[gy][gx][k] = float(acc[k] / std::max(1L, c));
                }
            d.w = BW;
            d.h = BH;
            d.pixels.resize(size_t(BW) * BH);
            for (int y = 0; y < BH; ++y) {
                float fy = std::min(float(GH - 1), std::max(0.f, (y + 0.5f) * GH / BH - 0.5f));
                int y0 = int(fy), y1 = std::min(GH - 1, y0 + 1);
                float ty = fy - y0;
                for (int x = 0; x < BW; ++x) {
                    float fx = std::min(float(GW - 1), std::max(0.f, (x + 0.5f) * GW / BW - 0.5f));
                    int x0 = int(fx), x1 = std::min(GW - 1, x0 + 1);
                    float tx = fx - x0;
                    // Darker towards the edges.
                    float ex = (x - BW / 2.f) / (BW / 2.f), ey = (y - BH / 2.f) / (BH / 2.f);
                    float dim = 0.34f * std::max(0.f, 1.f - 0.45f * (ex * ex + ey * ey));
                    uint32_t c[3];
                    for (int k = 0; k < 3; ++k) {
                        float v = (grid[y0][x0][k] * (1 - tx) + grid[y0][x1][k] * tx) * (1 - ty) +
                                  (grid[y1][x0][k] * (1 - tx) + grid[y1][x1][k] * tx) * ty;
                        c[k] = uint32_t(std::min(255.f, v * dim + 6));
                    }
                    d.pixels[size_t(y) * BW + x] = 0xFF000000u | c[0] << 16 | c[1] << 8 | c[2];
                }
            }
        } else if (px && w > 0 && h > 0 && req.composed) {
            // Shrink big covers first (averaging), then lay out the pieces.
            double s = std::min(1.0, 480.0 / std::max(w, h));
            int sw = std::max(1, int(w * s + 0.5)), sh = std::max(1, int(h * s + 0.5));
            std::vector<uint8_t> small(size_t(sw) * sh * 4);
            for (int y = 0; y < sh; ++y) {
                int y0 = y * h / sh, y1 = std::max(y0 + 1, (y + 1) * h / sh);
                for (int x = 0; x < sw; ++x) {
                    int x0 = x * w / sw, x1 = std::max(x0 + 1, (x + 1) * w / sw);
                    unsigned acc[4] = {0, 0, 0, 0}, c = 0;
                    for (int yy = y0; yy < y1; ++yy)
                        for (int xx = x0; xx < x1; ++xx, ++c)
                            for (int k = 0; k < 4; ++k) acc[k] += px[(size_t(yy) * w + xx) * 4 + k];
                    for (int k = 0; k < 4; ++k) small[(size_t(y) * sw + x) * 4 + k] = uint8_t(acc[k] / c);
                }
            }
            // A real cartridge photo or label scan, when ScreenScraper had one.
            if (!req.cart.empty() && !is_file(req.cart)) req.cart.clear();
            if (!req.label.empty() && (!req.cart.empty() || !is_file(req.label))) req.label.clear();
            artcompose::Piece extra;
            int ew = 0, eh = 0, en = 0;
            const std::string& ef = !req.cart.empty() ? req.cart : req.label;
            unsigned char* epx = ef.empty() ? nullptr : stbi_load(ef.c_str(), &ew, &eh, &en, 4);
            if (epx && ew > 0 && eh > 0) extra = {epx, ew, eh};
            artcompose::Picture pic =
                artcompose::compose(small.data(), sw, sh, req.support, req.region, kComposedW, kComposedH, true,
                                    !req.cart.empty() && extra.rgba ? &extra : nullptr,
                                    req.cart.empty() && extra.rgba ? &extra : nullptr);
            if (epx) stbi_image_free(epx);
            d.w = pic.w;
            d.h = pic.h;
            d.pixels.resize(size_t(pic.w) * pic.h);
            for (size_t i = 0; i < d.pixels.size(); ++i)
                d.pixels[i] = uint32_t(pic.rgba[i * 4 + 3]) << 24 | uint32_t(pic.rgba[i * 4]) << 16 |
                              uint32_t(pic.rgba[i * 4 + 1]) << 8 | pic.rgba[i * 4 + 2];
        } else if (px && w > 0 && h > 0) {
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
    if (!composed_) return get_file(key_for(g), file_for(g));
    const std::string& id = Library::systems()[g.system].id;
    DecReq r;
    r.key = key_for(g);
    r.file = file_for(g);
    r.composed = true;
    r.support = artcompose::support_for(id);
    r.region = artcompose::region_for(id, stem_of(g.path));
    if (!r.support.empty()) {  // checked for on the decoding thread
        r.cart = cart_file(r.key);
        r.label = label_file(r.key);
    }
    return get_req(std::move(r));
}

const ArtImage* BoxArt::get_plain(const Game& g) {
    if (!composed_) return get(nullptr, g);
    return get_file("plain:" + key_for(g), file_for(g));
}

const ArtImage* BoxArt::backdrop(const Game& g) {
    DecReq r;
    r.key = "bg:" + key_for(g);
    r.file = file_for(g);
    r.backdrop = true;
    return get_req(std::move(r));
}

const ArtImage* BoxArt::get_file(const std::string& key, const std::string& file) {
    DecReq r;
    r.key = key;
    r.file = file;
    return get_req(std::move(r));
}

const ArtImage* BoxArt::get_req(DecReq req) {
    const std::string key = req.key;
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        lru_.remove(key);
        lru_.push_front(key);
        return it->second.tex ? &it->second : nullptr;
    }
    if (pending_.insert(key).second) {
        std::lock_guard<std::mutex> l(dec_mu_);
        dec_queue_.push_back(std::move(req));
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
        for (auto& q : dec_queue_) queued.insert(q.key);
        for (auto p = pending_.begin(); p != pending_.end();)
            p = queued.count(*p) ? std::next(p) : pending_.erase(p);
    }
    for (Decoded& d : done) {
        pending_.erase(d.key);
        bool any_style = d.key.rfind("plain:", 0) == 0 || d.key.rfind("bg:", 0) == 0;
        if (!any_style && d.composed != composed_) continue;  // made before the style changed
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
        if (c != cache_.end()) {  // shown again from the new file (or as none)
            if (c->second.tex) SDL_DestroyTexture(c->second.tex);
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


// ---- Box art finder ----

int BoxArt::download_name(const std::string& system_id, const std::string& name, const std::string& dest,
                          std::atomic<int>* pid) {
    std::string tmp = dest + ".part";
    std::string cur = name;
    for (int hop = 0; hop < 3; ++hop) {
        std::string url = url_for(system_id, cur);
        int rc = fetch(url, tmp, insecure_, nullptr, pid);
        if ((rc == 60 || rc == 77) && !insecure_) {
            insecure_ = true;
            rc = fetch(url, tmp, true, nullptr, pid);
        }
        if (rc != 0 && rc != 22 && github_) {
            github_ = false;
            rc = fetch(url_for(system_id, cur), tmp, insecure_, nullptr, pid);
        }
        if (rc != 0) {
            std::remove(tmp.c_str());
            if (rc != 22) last_error_ = rc;
            return rc;
        }
        if (looks_like_image(tmp)) {
            if (std::rename(tmp.c_str(), dest.c_str()) == 0) return 0;
            std::remove(tmp.c_str());
            return 23;
        }
        // GitHub's copy keeps some covers as links to another name.
        std::string target = read_file(tmp);
        std::remove(tmp.c_str());
        if (target.size() > 4 && target.size() < 300 && target.compare(target.size() - 4, 4, ".png") == 0 &&
            target.find('/') == std::string::npos && target.find('\n') == std::string::npos) {
            cur = target.substr(0, target.size() - 4);
            continue;
        }
        return 22;
    }
    return 22;
}

std::shared_ptr<const std::vector<std::string>> BoxArt::names_for(
    const std::string& system_id, std::string* error, std::shared_ptr<const std::vector<artmatch::Parsed>>* parsed) {
    std::lock_guard<std::mutex> l(index_mu_);
    auto it = indexes_.find(system_id);
    if (it != indexes_.end()) {
        if (parsed) *parsed = it->second.parsed;
        return it->second.names;
    }
    const char* lib = libretro_system(system_id);
    if (!lib) {
        if (error) *error = "The collection has no box art for this system.";
        return nullptr;
    }
    mkdir(art_dir_.c_str(), 0755);
    std::string cache = art_dir_ + "/names-" + system_id + ".txt";
    std::vector<std::string> names, stale;
    long long fetched = 0;
    {
        std::ifstream f(cache);
        std::string line;
        if (std::getline(f, line) && line.rfind("# ", 0) == 0) {
            fetched = std::atoll(line.c_str() + 2);
            while (std::getline(f, line))
                if (!line.empty()) stale.push_back(line);
        }
    }
    long long now = (long long)time(nullptr);
    // Kept 30 days (a MiSTer without the date yet keeps what it has).
    if (!stale.empty() && (now < 1600000000 || now - fetched < 30LL * 86400)) {
        names = std::move(stale);
    } else {
        std::string why, tmp = art_dir_ + "/names.part";
        int http = 0;
        if (github_) {
            // GitHub: the repository's top folder, then its Named_Boxarts folder.
            std::string repo = lib;
            for (char& c : repo)
                if (c == ' ') c = '_';
            std::string api = api_base_ + "/repos/libretro-thumbnails/" + url_encode(repo) + "/git/trees/";
            int rc = fetch(api + "master", tmp, insecure_, &http, &finder_pid_);
            if ((rc == 60 || rc == 77) && !insecure_) {
                insecure_ = true;
                rc = fetch(api + "master", tmp, true, &http, &finder_pid_);
            }
            std::string sha;
            if (rc == 0 && http == 200)
                for (auto& e : tree_entries(read_file(tmp)))
                    if (e.first == "Named_Boxarts") sha = e.second;
            if (!sha.empty()) {
                rc = fetch(api + sha, tmp, insecure_, &http, &finder_pid_);
                if (rc == 0 && http == 200)
                    for (auto& e : tree_entries(read_file(tmp)))
                        if (e.first.size() > 4 && e.first.compare(e.first.size() - 4, 4, ".png") == 0)
                            names.push_back(e.first.substr(0, e.first.size() - 4));
            }
            if (names.empty())
                why = rc != 0 ? "couldn't reach GitHub (curl " + std::to_string(rc) + ")"
                    : http == 403 || http == 429 ? "GitHub asked to wait (too many lookups this hour)"
                                                 : "GitHub answered " + std::to_string(http);
            std::fprintf(stderr, "spark: box art finder: %s names from GitHub: %d%s%s\n", system_id.c_str(),
                         int(names.size()), why.empty() ? "" : ", ", why.c_str());
        }
        if (names.empty()) {
            // libretro's own server lists the folder as a web page.
            std::string url = base_url_ + "/" + url_encode(lib) + "/Named_Boxarts/";
            int rc = fetch(url, tmp, insecure_, &http, &finder_pid_);
            if ((rc == 60 || rc == 77) && !insecure_) {
                insecure_ = true;
                rc = fetch(url, tmp, true, &http, &finder_pid_);
            }
            if (rc == 0 && http == 200) {
                std::string page = read_file(tmp);
                size_t p = 0;
                while ((p = page.find("href=\"", p)) != std::string::npos) {
                    p += 6;
                    size_t e = page.find('"', p);
                    if (e == std::string::npos) break;
                    std::string n = url_decode(html_unescape(page.substr(p, e - p)));
                    if (n.size() > 4 && n.compare(n.size() - 4, 4, ".png") == 0 && n.find('/') == std::string::npos)
                        names.push_back(n.substr(0, n.size() - 4));
                    p = e;
                }
            }
            if (names.empty() && why.empty())
                why = rc != 0 ? "no network (curl " + std::to_string(rc) + ")" : "the server answered " + std::to_string(http);
            std::fprintf(stderr, "spark: box art finder: %s names from %s: %d\n", system_id.c_str(), base_url_.c_str(),
                         int(names.size()));
        }
        std::remove(tmp.c_str());
        if (names.empty() && !stale.empty()) {
            names = std::move(stale);  // old list, better than none
        } else if (names.empty()) {
            if (error) *error = "Couldn\xE2\x80\x99t get the collection\xE2\x80\x99s names: " + why + ".";
            return nullptr;
        } else {
            std::sort(names.begin(), names.end());
            names.erase(std::unique(names.begin(), names.end()), names.end());
            std::ofstream out(cache + ".tmp");
            out << "# " << now << "\n";
            for (auto& n : names) out << n << "\n";
            out.close();
            std::rename((cache + ".tmp").c_str(), cache.c_str());
        }
    }
    auto pv = std::make_shared<std::vector<artmatch::Parsed>>();
    pv->reserve(names.size());
    for (auto& n : names) pv->push_back(artmatch::parse(n));
    Index ix;
    ix.names = std::make_shared<const std::vector<std::string>>(std::move(names));
    ix.parsed = pv;
    indexes_[system_id] = ix;
    if (parsed) *parsed = ix.parsed;
    return ix.names;
}

std::vector<artmatch::Suggestion> BoxArt::suggest(const std::string& system_id, const std::string& path,
                                                  const std::string& query, size_t n, std::string* error) {
    std::shared_ptr<const std::vector<artmatch::Parsed>> parsed;
    auto names = names_for(system_id, error, &parsed);
    if (!names) return {};
    if (!query.empty()) return artmatch::suggest(*names, *parsed, query, n, true);
    return artmatch::suggest(*names, *parsed, stem_of(path), n);
}

void BoxArt::note_fresh(const std::string& key) {
    std::lock_guard<std::mutex> l(dl_mu_);
    fresh_.push_back(key);
    changed_ = true;
}

bool BoxArt::pick(const std::string& system_id, const std::string& path, const std::string& name, std::string* error,
                  std::atomic<int>* pid) {
    std::atomic<int> local{0};
    if (!pid) pid = &local;
    if (name.empty() || name.find('/') != std::string::npos || !libretro_system(system_id)) {
        if (error) *error = "That isn't a name in the collection.";
        return false;
    }
    std::string key = key_of(system_id, path);
    mkdir(art_dir_.c_str(), 0755);
    mkdir((art_dir_ + "/" + system_id).c_str(), 0755);
    int rc = download_name(system_id, name, art_dir_ + "/" + key + ".png", pid);
    if (rc != 0) {
        if (error)
            *error = rc == 22 ? "The collection doesn\xE2\x80\x99t have that picture any more."
                              : "Couldn\xE2\x80\x99t download it (curl " + std::to_string(rc) + ").";
        return false;
    }
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        missing_set_.erase(key);
        cleared_.erase(key);
    }
    std::ofstream(art_dir_ + "/picked.txt", std::ios::app) << key << "\t" << name << "\n";
    set_source(key, "pick");
    std::fprintf(stderr, "spark: box art finder: %s -> %s\n", key.c_str(), name.c_str());
    note_fresh(key);
    return true;
}

bool BoxArt::use_file(const std::string& system_id, const std::string& path, const std::string& file,
                      std::string* error) {
    int w = 0, h = 0, n = 0;
    if (!looks_like_image(file) || !stbi_info(file.c_str(), &w, &h, &n) || w < 16 || h < 16 || w > 4096 || h > 4096) {
        std::remove(file.c_str());
        if (error) *error = "That isn\xE2\x80\x99t a PNG or JPEG picture Spark can show.";
        return false;
    }
    std::string key = key_of(system_id, path);
    mkdir(art_dir_.c_str(), 0755);
    mkdir((art_dir_ + "/" + system_id).c_str(), 0755);
    std::string dest = art_dir_ + "/" + key + ".png";
    if (std::rename(file.c_str(), dest.c_str()) != 0) {
        std::string data = read_file(file);
        std::ofstream out(dest, std::ios::binary);
        out.write(data.data(), std::streamsize(data.size()));
        std::remove(file.c_str());
        if (!out) {
            if (error) *error = "Couldn\xE2\x80\x99t save it on the SD card.";
            return false;
        }
    }
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        missing_set_.erase(key);
        cleared_.erase(key);
    }
    std::ofstream(art_dir_ + "/picked.txt", std::ios::app) << key << "\t(own picture)\n";
    set_source(key, "upload");
    note_fresh(key);
    return true;
}

void BoxArt::set_source(const std::string& key, const std::string& src) {
    std::lock_guard<std::mutex> l(dl_mu_);
    sources_[key] = src;
    std::ofstream(art_dir_ + "/sources.txt", std::ios::app) << key << "\t" << src << "\n";
}

std::string BoxArt::raw_source(const std::string& key) const {
    auto it = sources_.find(key);
    if (it != sources_.end()) return it->second;
    // Older downloads weren't recorded: libretro didn't have it, so ScreenScraper did.
    return missing_set_.count(key) ? "screenscraper" : "libretro";
}

static double mono_now() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

void BoxArt::note_done() {
    int d = ++run_done_;
    std::lock_guard<std::mutex> l(rate_mu_);
    double t = mono_now();
    rate_.emplace_back(t, d);
    while (rate_.size() > 2 && t - rate_.front().first > 300) rate_.pop_front();  // the last five minutes
}

void BoxArt::progress(int* done, int* total, int* secs_left) const {
    *done = std::min(int(run_done_), int(run_total_));
    *total = run_total_;
    *secs_left = -1;
    std::lock_guard<std::mutex> l(rate_mu_);
    if (rate_.size() < 5 || paused_) return;
    double span = rate_.back().first - rate_.front().first;
    int n = rate_.back().second - rate_.front().second;
    if (span < 60 || n <= 0) return;
    *secs_left = int((*total - *done) * span / n);
}

std::string BoxArt::phase() const {
    if (guessing_now_) return "best guess";
    int p = phase_;
    return p == 1 ? "ScreenScraper" : p == 3 ? "cartridges" : "libretro";
}

std::string BoxArt::source_of(const Game& g, bool* cart) const {
    std::string key = key_for(g);
    if (cart) *cart = is_file(cart_file(key)) || is_file(label_file(key));
    if (!is_file(art_dir_ + "/" + key + ".png")) return "";
    std::string src;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        src = raw_source(key);
    }
    if (src == "screenscraper") return "ScreenScraper";
    if (src == "guess") return "best guess";
    if (src == "pick") return "your pick";
    if (src == "upload") return "your picture";
    return "libretro";
}

void BoxArt::clear_art(const std::string& system_id, const std::string& path) {
    std::string key = key_of(system_id, path);
    std::remove((art_dir_ + "/" + key + ".png").c_str());
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        if (cleared_.insert(key).second) std::ofstream(art_dir_ + "/cleared.txt", std::ios::app) << key << "\n";
    }
    std::fprintf(stderr, "spark: box art finder: %s cleared\n", key.c_str());
    note_fresh(key);
}

bool BoxArt::has_art(const std::string& system_id, const std::string& path) const {
    return is_file(art_dir_ + "/" + key_of(system_id, path) + ".png");
}

void BoxArt::run_guesses(int* net_failures) {
    std::vector<std::pair<std::string, std::string>> games;
    {
        std::lock_guard<std::mutex> l(dl_mu_);
        games = guess_games_;
    }
    std::map<std::string, std::vector<std::string>> by_system;
    for (auto& g : games) by_system[g.first].push_back(g.second);
    guessing_now_ = true;
    int logged = 0;
    for (auto& sys : by_system) {
        if (dl_stop_) break;
        std::vector<std::string> todo;
        for (auto& path : sys.second) {
            std::string key = key_of(sys.first, path);
            std::lock_guard<std::mutex> l(dl_mu_);
            if (!guess_tried_.count(key) && !cleared_.count(key) && !is_file(art_dir_ + "/" + key + ".png"))
                todo.push_back(path);
        }
        if (todo.empty()) continue;
        std::string err;
        std::shared_ptr<const std::vector<artmatch::Parsed>> parsed;
        auto names = names_for(sys.first, &err, &parsed);
        if (!names) {
            std::fprintf(stderr, "spark: box art: best guess for %s: %s\n", sys.first.c_str(), err.c_str());
            continue;
        }
        for (auto& path : todo) {
            while (paused_ && !dl_stop_) {
                std::unique_lock<std::mutex> l(dl_mu_);
                dl_cv_.wait_for(l, std::chrono::milliseconds(500));
            }
            if (dl_stop_) break;
            std::string key = key_of(sys.first, path), stem = stem_of(path);
            {
                std::lock_guard<std::mutex> l(dl_mu_);
                current_ = stem.substr(0, stem.find(" ("));
            }
            double score = 0;
            std::string name = artmatch::best_guess(*names, *parsed, stem, &score);
            bool done = true;
            if (!name.empty()) {
                int rc = download_name(sys.first, name, art_dir_ + "/" + key + ".png", &curl_pid_);
                if (rc == 0) {
                    ++guessed_;
                    *net_failures = 0;
                    std::ofstream(art_dir_ + "/guessed.txt", std::ios::app) << key << "\t" << name << "\n";
                    set_source(key, "guess");
                    if (logged++ < 5) std::fprintf(stderr, "spark: box art: best guess %s -> %s\n", key.c_str(), name.c_str());
                    note_fresh(key);
                } else if (rc != 22) {
                    done = false;
                    if (++*net_failures >= 3) {
                        offline_ = true;
                        break;
                    }
                }
            }
            if (done) {
                std::lock_guard<std::mutex> l(dl_mu_);
                guess_tried_.insert(key);
                std::ofstream(art_dir_ + "/guess-tried.txt", std::ios::app) << key << "\n";
            }
        }
        if (offline_) break;
    }
    guessing_now_ = false;
}

void BoxArt::finder_post(std::function<void()> task, const std::string& preview_key) {
    std::lock_guard<std::mutex> l(finder_mu_);
    if (finder_stop_) return;
    if (!finder_thread_.joinable()) finder_thread_ = std::thread([this] { finder_loop(); });
    if (!preview_key.empty()) {
        // Only the newest few previews matter: the player has scrolled on.
        int kept = 0;
        for (auto it = finder_tasks_.rbegin(); it != finder_tasks_.rend();) {
            if (!it->first.empty() && ++kept > 2) {
                previews_.erase(it->first);  // asked for again if it comes back on screen
                it = decltype(it)(finder_tasks_.erase(std::next(it).base()));
            } else {
                ++it;
            }
        }
    }
    finder_tasks_.emplace_back(preview_key, std::move(task));
    finder_cv_.notify_one();
}

void BoxArt::finder_loop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> l(finder_mu_);
            finder_cv_.wait(l, [&] { return finder_stop_ || !finder_tasks_.empty(); });
            if (finder_stop_) return;
            // Look-ups and picks first, then the newest preview.
            auto it = std::find_if(finder_tasks_.begin(), finder_tasks_.end(),
                                   [](const std::pair<std::string, std::function<void()>>& t) { return t.first.empty(); });
            if (it == finder_tasks_.end()) it = std::prev(finder_tasks_.end());
            task = std::move(it->second);
            finder_tasks_.erase(it);
        }
        task();
    }
}

void BoxArt::finder_lookup(const std::string& system_id, const std::string& path) {
    int gen;
    {
        std::lock_guard<std::mutex> l(finder_mu_);
        gen = ++lookup_gen_;
        finder_state_.busy = 1;
        finder_state_.error.clear();
        finder_state_.picked.clear();
        finder_state_.results.clear();
        ++finder_state_.revision;
    }
    finder_post([this, gen, system_id, path] {
        std::string err;
        auto res = suggest(system_id, path, "", 12, &err);
        std::lock_guard<std::mutex> l(finder_mu_);
        if (gen != lookup_gen_) return;
        finder_state_.busy = 0;
        finder_state_.results = std::move(res);
        finder_state_.error = err;
        if (finder_state_.results.empty() && err.empty()) finder_state_.error = "No names in the collection look like this game.";
        ++finder_state_.revision;
        changed_ = true;
    });
}

void BoxArt::finder_pick(const std::string& system_id, const std::string& path, const std::string& name) {
    int gen;
    {
        std::lock_guard<std::mutex> l(finder_mu_);
        gen = lookup_gen_;
        finder_state_.busy = 2;
        finder_state_.error.clear();
        ++finder_state_.revision;
    }
    finder_post([this, gen, system_id, path, name] {
        std::string err;
        bool ok = pick(system_id, path, name, &err, &finder_pid_);
        std::lock_guard<std::mutex> l(finder_mu_);
        if (gen != lookup_gen_) return;
        finder_state_.busy = 0;
        if (ok) finder_state_.picked = name;
        else finder_state_.error = err;
        ++finder_state_.revision;
        changed_ = true;
    });
}

void BoxArt::finder_clear(const std::string& system_id, const std::string& path) {
    clear_art(system_id, path);
    std::lock_guard<std::mutex> l(finder_mu_);
    finder_state_.picked.clear();
    ++finder_state_.revision;
}

const ArtImage* BoxArt::preview(SDL_Renderer* ren, const std::string& system_id, const std::string& name,
                                bool* failed) {
    (void)ren;
    std::string pk = system_id + "/" + name;
    std::string file = art_dir_ + "/.preview/" + std::to_string(std::hash<std::string>()(pk)) + ".png";
    int st;
    bool post = false;
    {
        std::lock_guard<std::mutex> l(finder_mu_);
        auto it = previews_.find(pk);
        if (it == previews_.end()) {
            previews_[pk] = 0;
            post = true;
            st = 0;
        } else {
            st = it->second;
        }
    }
    if (post) {
        finder_post([this, pk, system_id, name, file] {
            mkdir(art_dir_.c_str(), 0755);
            mkdir((art_dir_ + "/.preview").c_str(), 0755);
            int rc = download_name(system_id, name, file, &finder_pid_);
            std::lock_guard<std::mutex> l(finder_mu_);
            previews_[pk] = rc == 0 ? 1 : 2;
            changed_ = true;
        }, pk);
    }
    if (failed) *failed = st == 2;
    if (st != 1) return nullptr;
    return get_file("preview:" + pk, file);
}

}  // namespace spark
