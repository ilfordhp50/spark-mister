// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "wiki.h"
#include "net.h"

#include <dirent.h>

#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

#include "screenscraper.h"  // Json

extern char** environ;

namespace spark {

namespace {

std::string stem_of(const std::string& path) {
    size_t s = path.find_last_of('/');
    std::string name = s == std::string::npos ? path : path.substr(s + 1);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// What a page about a game on this system says somewhere in its opening.
std::vector<const char*> console_words(const std::string& id) {
    if (id == "NES") return {"nintendo entertainment system", "nes", "famicom"};
    if (id == "SNES") return {"super nintendo", "snes", "super nes", "super famicom"};
    if (id == "Genesis") return {"genesis", "mega drive"};
    if (id == "MasterSystem") return {"master system", "mark iii", "sega mark"};
    if (id == "Gameboy") return {"game boy"};
    if (id == "GameboyColor") return {"game boy"};
    if (id == "GBA") return {"game boy advance", "gba"};
    if (id == "TurboGrafx16") return {"turbografx", "pc engine"};
    if (id == "PSX") return {"playstation"};
    if (id == "NeoGeo") return {"neo geo", "neo-geo"};
    if (id == "Atari2600") return {"atari 2600", "atari vcs", "video computer system", "2600"};
    if (id == "Arcade") return {"arcade"};
    return {};
}

bool has_word(const std::string& text, const std::string& w) {
    for (size_t p = text.find(w); p != std::string::npos; p = text.find(w, p + 1)) {
        bool a = p == 0 || !std::isalnum(static_cast<unsigned char>(text[p - 1]));
        size_t e = p + w.size();
        bool b = e >= text.size() || !std::isalnum(static_cast<unsigned char>(text[e]));
        if (a && b) return true;
    }
    return false;
}

std::string escape(const std::string& s) {  // one line in the cache
    std::string o;
    for (char c : s) {
        if (c == '\n') o += "\\n";
        else if (c == '\t') o += ' ';
        else if (c == '\\') o += "\\\\";
        else if (c != '\r') o += c;
    }
    return o;
}

std::string unescape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            o += s[i] == 'n' ? '\n' : s[i];
        } else {
            o += s[i];
        }
    }
    return o;
}

// The name before a subtitle: "Final Fantasy: Mystic Quest" -> "Final Fantasy".
std::string main_title(const std::string& t) {
    size_t cut = std::string::npos;
    for (const char* sep : {":", " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 "}) cut = std::min(cut, t.find(sep));
    return cut == std::string::npos ? t : t.substr(0, cut);
}

}  // namespace

std::string Wiki::squash(const std::string& title) {
    std::string t = title;
    // Drop "(video game)", "(1991 video game)", "(USA)" and the like.
    std::string out;
    int depth = 0;
    for (char c : t) {
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) out += c;
    }
    std::string s;
    std::string word;
    auto flush = [&]() {
        if (word.empty()) return;
        if (word != "the" && word != "a" && word != "an") s += word;
        word.clear();
    };
    for (unsigned char c : lower(out)) {
        if (c == '&') { flush(); s += "and"; continue; }
        if (std::isalnum(c)) word += char(c);
        else if (c == '\'' || c == 0xE2) continue;  // apostrophes (also the curly one's lead byte)
        else if (c >= 0x80) continue;
        else flush();
    }
    flush();
    // Roman numerals at the end read the same as digits.
    static const std::pair<const char*, const char*> roman[] = {{"ii", "2"}, {"iii", "3"}, {"iv", "4"}, {"v", "5"}};
    for (auto& r : roman) {
        size_t n = std::string(r.first).size();
        if (s.size() > n && s.compare(s.size() - n, n, r.first) == 0 && std::isalpha(static_cast<unsigned char>(s[s.size() - n - 1]))) {
            // only when the numeral was its own word: "metroidii" came from "Metroid II"
            std::string base = s.substr(0, s.size() - n);
            s = base + r.second;
            break;
        }
    }
    return s;
}

std::string Wiki::pick(const std::string& json, const std::string& title, const std::string& system_id) {
    Json j;
    if (!Json::parse(json, j)) return "";
    const Json& pages = j["query"]["pages"];
    // Search order (pages come keyed by id; "index" is the rank).
    std::vector<const Json*> list;
    if (pages.type == Json::Object)
        for (auto& f : pages.fields) list.push_back(&f.second);
    else if (pages.type == Json::Array)
        for (auto& p : pages.items) list.push_back(&p);
    std::sort(list.begin(), list.end(), [](const Json* a, const Json* b) {
        return std::atoi((*a)["index"].text().c_str()) < std::atoi((*b)["index"].text().c_str());
    });
    const std::string want = squash(title);
    if (want.size() < 2) return "";
    auto words = console_words(system_id);
    // Two passes: the exact name first, then a name with a subtitle on one side.
    for (int pass = 0; pass < 2; ++pass)
    for (const Json* p : list) {
        std::string ptitle = (*p)["title"].text();
        std::string extract = (*p)["extract"].text();
        std::string desc = lower((*p)["description"].text());
        if (extract.size() < 80) continue;
        std::string head = lower(extract.substr(0, 1500));
        // About a video game.
        if (desc.find("video game") == std::string::npos && head.find("video game") == std::string::npos) continue;
        if (desc.find("series") != std::string::npos || desc.find("franchise") != std::string::npos) continue;
        // The same name: equal, or one is the other plus a subtitle.
        std::string got = squash(ptitle);
        bool same = pass == 0 ? got == want
                              : squash(main_title(ptitle)) == want || squash(main_title(title)) == got;
        if (!same) continue;
        // On this console (skipped for systems with no words).
        if (!words.empty()) {
            bool on = false;
            for (const char* w : words) on = on || has_word(head, w) || has_word(desc, w);
            if (!on) continue;
        }
        // The opening paragraphs, up to about 900 characters.
        std::string out;
        size_t a = 0;
        while (a < extract.size() && out.size() < 900) {
            size_t e = extract.find('\n', a);
            std::string para = extract.substr(a, e == std::string::npos ? std::string::npos : e - a);
            while (!para.empty() && std::isspace(static_cast<unsigned char>(para.back()))) para.pop_back();
            if (!para.empty()) {
                if (!out.empty()) out += "\n";
                out += para;
            }
            if (e == std::string::npos) break;
            a = e + 1;
        }
        return out;
    }
    return "";
}

Wiki::Wiki(std::string spark_dir) : dir_(std::move(spark_dir) + "/meta") {
    mkdir(dir_.c_str(), 0755);
    const char* env = std::getenv("SPARK_WIKI_BASE");
    base_ = env && *env ? env : "https://en.wikipedia.org/w/api.php";
    thread_ = std::thread([this] { run(); });
}

Wiki::~Wiki() {
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    int pid = curl_pid_;
    if (pid > 0) kill(pid, SIGTERM);
    if (thread_.joinable()) thread_.join();
}

void Wiki::load(const std::string& system_id) {
    if (loaded_[system_id]) return;
    loaded_[system_id] = true;
    std::ifstream f(dir_ + "/wiki-" + system_id + ".tsv", std::ios::binary);
    std::string line;
    auto& m = cache_[system_id];
    while (std::getline(f, line)) {
        size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        m[line.substr(0, tab)] = unescape(line.substr(tab + 1));
    }
}

std::string Wiki::get(const std::string& system_id, const std::string& path, bool* pending) {
    std::string stem = stem_of(path);
    std::lock_guard<std::mutex> l(mu_);
    load(system_id);
    if (pending) *pending = queued_.count(system_id + "/" + stem) > 0;
    auto& m = cache_[system_id];
    auto it = m.find(stem);
    return it == m.end() ? "" : it->second;
}

void Wiki::want(const std::string& system_id, const std::string& path, const std::string& title) {
    std::string stem = stem_of(path);
    {
        std::lock_guard<std::mutex> l(mu_);
        load(system_id);
        if (cache_[system_id].count(stem)) return;  // looked up already (found or not)
        std::string key = system_id + "/" + stem;
        if (queued_.count(key)) return;
        queued_[key] = true;
        jobs_.push_front({system_id, stem, title});  // the newest first: it's on screen
    }
    cv_.notify_all();
}

int Wiki::fetch(const std::string& url, const std::string& dest) {
    auto once = [&](bool insecure) {
        std::vector<std::string> args = {"curl", "-sfL", "--connect-timeout", "8", "--max-time", "30",
                                         "-A", "Spark/0.2 (MiSTer FPGA front end)", "-o", dest};
        add_tls_args(args, insecure);
        args.push_back(url);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(&a[0]);
        argv.push_back(nullptr);
        pid_t pid;
        {
            std::lock_guard<std::mutex> env(env_lock());
            if (posix_spawnp(&pid, "curl", nullptr, nullptr, argv.data(), environ) != 0) return -1;
        }
        curl_pid_ = pid;
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        curl_pid_ = 0;
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    };
    int rc = once(insecure_);
    if ((rc == 60 || rc == 77) && !insecure_) {  // no certificates on this card
        insecure_ = true;
        rc = once(true);
    }
    return rc;
}

void Wiki::run() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [&] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            job = jobs_.front();
            jobs_.pop_front();
        }
        while (paused_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            std::lock_guard<std::mutex> l(mu_);
            if (stop_) return;
        }
        std::string url = base_ +
                          "?action=query&format=json&formatversion=2&redirects=1&generator=search&gsrlimit=5"
                          "&gsrsearch=" +
                          url_encode(job.title + " video game") +
                          "&prop=extracts%7Cdescription&exintro=1&explaintext=1&exlimit=5";
        std::string tmp = dir_ + "/.wiki.json";
        int rc = fetch(url, tmp);
        std::string text;
        bool answered = rc == 0;
        if (answered) {
            std::ifstream f(tmp, std::ios::binary);
            std::ostringstream s;
            s << f.rdbuf();
            text = pick(s.str(), job.title, job.system_id);
        }
        std::remove(tmp.c_str());
        std::fprintf(stderr, "spark: wikipedia: %s: %s\n", job.title.c_str(),
                     !answered ? ("curl " + std::to_string(rc)).c_str() : text.empty() ? "no page" : "found");
        std::lock_guard<std::mutex> l(mu_);
        queued_.erase(job.system_id + "/" + job.stem);
        if (!answered) {  // offline: try again another time
            changed_ = true;
            continue;
        }
        cache_[job.system_id][job.stem] = text;
        std::ofstream f(dir_ + "/wiki-" + job.system_id + ".tsv", std::ios::binary | std::ios::app);
        f << job.stem << '\t' << escape(text) << '\n';
        changed_ = true;
    }
}

void Wiki::retry_missing() {
    std::lock_guard<std::mutex> l(mu_);
    DIR* d = opendir(dir_.c_str());
    if (d) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.rfind("wiki-", 0) != 0 || n.size() < 9 || n.compare(n.size() - 4, 4, ".tsv") != 0) continue;
            std::string path = dir_ + "/" + n;
            std::map<std::string, std::string> keep;  // the last answer for each game
            {
                std::ifstream f(path, std::ios::binary);
                std::string line;
                while (std::getline(f, line)) {
                    size_t t = line.find('\t');
                    if (t == std::string::npos) continue;
                    keep[line.substr(0, t)] = line.substr(t + 1);
                }
            }
            std::ofstream f(path + ".tmp", std::ios::binary);
            for (auto& kv : keep)
                if (!kv.second.empty()) f << kv.first << '\t' << kv.second << '\n';
            f.close();
            std::rename((path + ".tmp").c_str(), path.c_str());
        }
        closedir(d);
    }
    cache_.clear();
    loaded_.clear();
    queued_.clear();
    changed_ = true;
}

}  // namespace spark
