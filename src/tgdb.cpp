// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tgdb.h"
#include "net.h"

#include <dirent.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#include "screenscraper.h"  // Json
#include "wiki.h"           // Wiki::squash

#ifndef SPARK_TGDB_APIKEY
#define SPARK_TGDB_APIKEY ""
#endif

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

std::string escape(const std::string& s) {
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

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out;
    size_t a = 0;
    for (;;) {
        size_t t = line.find('\t', a);
        out.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
        if (t == std::string::npos) break;
        a = t + 1;
    }
    return out;
}

std::string main_title(const std::string& t) {
    size_t cut = std::string::npos;
    for (const char* sep : {":", " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 "}) cut = std::min(cut, t.find(sep));
    return cut == std::string::npos ? t : t.substr(0, cut);
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

std::vector<std::string> ids_of(const Json& a) {
    std::vector<std::string> out;
    for (const Json& x : a.items)
        if (!x.text().empty()) out.push_back(x.text());
    return out;
}

}  // namespace

int TheGamesDB::platform(const std::string& id) {
    if (id == "NES") return 7;
    if (id == "SNES") return 6;
    if (id == "Genesis") return 18;
    if (id == "MasterSystem") return 35;
    if (id == "Gameboy") return 4;
    if (id == "GameboyColor") return 41;
    if (id == "GBA") return 5;
    if (id == "TurboGrafx16") return 34;
    if (id == "PSX") return 10;
    if (id == "NeoGeo") return 24;
    if (id == "Atari2600") return 22;
    if (id == "Arcade") return 23;
    return 0;
}

TheGamesDB::Hit TheGamesDB::pick(const std::string& json, const std::string& title) {
    Hit hit;
    Json j;
    if (!Json::parse(json, j)) return hit;
    const Json& games = j["data"]["games"];
    const std::string want = Wiki::squash(title), want_main = Wiki::squash(main_title(title));
    if (want.size() < 2) return hit;
    for (int pass = 0; pass < 2; ++pass)
        for (const Json& g : games.items) {
            std::vector<std::string> names = {g["game_title"].text()};
            for (const Json& a : g["alternates"].items) names.push_back(a.text());
            bool same = false;
            for (const std::string& n : names) {
                if (n.empty()) continue;
                std::string got = Wiki::squash(n);
                same = same || (pass == 0 ? got == want : Wiki::squash(main_title(n)) == want || want_main == got);
            }
            if (!same) continue;
            hit.found = true;
            hit.info.desc = g["overview"].text();
            std::string date = g["release_date"].text();
            if (date.size() >= 4 && std::isdigit(static_cast<unsigned char>(date[0]))) hit.info.year = date.substr(0, 4);
            std::string p = g["players"].text();
            if (!p.empty() && p != "0") hit.info.players = p;
            hit.genres = ids_of(g["genres"]);
            hit.developers = ids_of(g["developers"]);
            hit.publishers = ids_of(g["publishers"]);
            return hit;
        }
    return hit;
}

std::map<std::string, std::string> TheGamesDB::names(const std::string& json, const std::string& list) {
    std::map<std::string, std::string> out;
    Json j;
    if (!Json::parse(json, j)) return out;
    const Json& d = j["data"][list];
    if (d.type == Json::Object)
        for (auto& f : d.fields) out[f.first] = f.second["name"].text();
    else
        for (const Json& x : d.items) out[x["id"].text()] = x["name"].text();
    return out;
}

TheGamesDB::TheGamesDB(std::string spark_dir) : dir_(spark_dir + "/meta") {
    mkdir(dir_.c_str(), 0755);
    const char* env = std::getenv("SPARK_TGDB_BASE");
    base_ = env && *env ? env : "https://api.thegamesdb.net";
    key_ = SPARK_TGDB_APIKEY;
    {   // A key on the card wins (for testing a new one).
        std::ifstream f(spark_dir + "/thegamesdb.ini");
        std::string line;
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.rfind("apikey=", 0) == 0 && line.size() > 7) {
                key_ = line.substr(7);
                own_key_ = true;
            }
        }
    }
    std::fprintf(stderr, "spark: thegamesdb: %s\n", key_.empty() ? "no API key" : own_key_ ? "your own API key" : "Spark's API key");
    if (!key_.empty()) thread_ = std::thread([this] { run(); });
}

TheGamesDB::~TheGamesDB() {
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    int pid = curl_pid_;
    if (pid > 0) kill(pid, SIGTERM);
    if (thread_.joinable()) thread_.join();
}

std::string TheGamesDB::problem() const {
    std::lock_guard<std::mutex> l(mu_);
    return problem_;
}

void TheGamesDB::load(const std::string& system_id) {
    if (loaded_[system_id]) return;
    loaded_[system_id] = true;
    std::ifstream f(dir_ + "/tgdb-" + system_id + ".tsv", std::ios::binary);
    std::string line;
    auto& m = cache_[system_id];
    while (std::getline(f, line)) {
        auto c = split_tabs(line);
        if (c.size() < 8) continue;
        GameInfo gi;
        gi.desc = unescape(c[2]);
        gi.genre = c[3];
        gi.year = c[4];
        gi.developer = c[5];
        gi.publisher = c[6];
        gi.players = c[7];
        m[c[0]] = {c[1] == "1", gi};
    }
}

GameInfo TheGamesDB::get(const std::string& system_id, const std::string& path, bool* found, bool* pending) {
    std::string stem = stem_of(path);
    std::lock_guard<std::mutex> l(mu_);
    load(system_id);
    if (pending) *pending = queued_.count(system_id + "/" + stem) > 0;
    auto& m = cache_[system_id];
    auto it = m.find(stem);
    if (found) *found = it != m.end() && it->second.first;
    return it == m.end() ? GameInfo{} : it->second.second;
}

void TheGamesDB::want(const std::string& system_id, const std::string& path, const std::string& title) {
    if (key_.empty() || platform(system_id) == 0) return;
    std::string stem = stem_of(path);
    {
        std::lock_guard<std::mutex> l(mu_);
        if (refused_) return;
        load(system_id);
        if (cache_[system_id].count(stem)) return;
        std::string key = system_id + "/" + stem;
        if (queued_.count(key)) return;
        queued_[key] = true;
        jobs_.push_front({system_id, stem, title});
    }
    cv_.notify_all();
}

int TheGamesDB::fetch(const std::string& url, const std::string& dest) {
    auto once = [&](bool insecure) {
        std::vector<std::string> args = {"curl", "-sfL", "--connect-timeout", "8", "--max-time", "60",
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
    // Every request carries an API key, so it's never sent without the
    // certificate check.
    int rc = once(false);
    if ((rc == 60 || rc == 77) && !cert_warned_) {
        cert_warned_ = true;
        std::fprintf(stderr, "spark: thegamesdb: can't check the server's certificate (curl %d); not sending the key\n", rc);
    }
    return rc;
}

void TheGamesDB::note_allowance(const std::string& json) {
    Json j;
    if (!Json::parse(json, j)) return;
    const Json& r = j["remaining_monthly_allowance"];
    if (r.type != Json::Number) return;
    remaining_ = std::atoi(r.text().c_str()) + std::atoi(j["extra_allowance"].text().c_str());
}

// Genre, developer and publisher names: from the card, or fetched (three
// requests) when missing or older than 90 days.
bool TheGamesDB::load_names() {
    if (names_loaded_) return true;
    struct L {
        const char* list;
        std::map<std::string, std::string>* into;
    };
    for (L l : {L{"genres", &genre_names_}, L{"developers", &dev_names_}, L{"publishers", &pub_names_}}) {
        std::string file = dir_ + "/tgdb-" + l.list + ".tsv";
        struct stat st;
        bool fresh = stat(file.c_str(), &st) == 0 && std::time(nullptr) - st.st_mtime < 90L * 24 * 3600;
        if (!fresh) {
            std::string name = l.list;
            name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
            std::string tmp = dir_ + "/.tgdb-names.json";
            int rc = fetch(base_ + "/v1/" + name + "?apikey=" + url_encode(key_), tmp);
            if (rc != 0) {
                std::remove(tmp.c_str());
                std::fprintf(stderr, "spark: thegamesdb: %s list: curl %d\n", l.list, rc);
                if (rc == 22) return false;  // refused: the caller says why
                if (stat(file.c_str(), &st) != 0) return false;  // offline, nothing kept
            } else {
                std::string json = read_file(tmp);
                std::remove(tmp.c_str());
                note_allowance(json);
                auto m = names(json, l.list);
                std::ofstream f(file + ".tmp", std::ios::binary);
                for (auto& kv : m) f << kv.first << '\t' << escape(kv.second) << '\n';
                f.close();
                std::rename((file + ".tmp").c_str(), file.c_str());
                std::fprintf(stderr, "spark: thegamesdb: %zu %s\n", m.size(), l.list);
            }
        }
        std::ifstream f(file, std::ios::binary);
        std::string line;
        while (std::getline(f, line)) {
            size_t t = line.find('\t');
            if (t != std::string::npos) (*l.into)[line.substr(0, t)] = unescape(line.substr(t + 1));
        }
    }
    names_loaded_ = true;
    return true;
}

void TheGamesDB::run() {
    {   // How much is left this month (this doesn't count against it).
        std::string tmp = dir_ + "/.tgdb-limit.json";
        if (fetch(base_ + "/v1/API/Limit?apikey=" + url_encode(key_), tmp) == 0) note_allowance(read_file(tmp));
        std::remove(tmp.c_str());
    }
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
        auto give_up = [&](const std::string& why) {
            std::lock_guard<std::mutex> l(mu_);
            refused_ = true;
            problem_ = why;
            jobs_.clear();
            queued_.clear();
            changed_ = true;
        };
        if (!load_names()) {
            if (remaining_ == 0) give_up("This month\xE2\x80\x99s lookups are used up.");
            else {
                std::lock_guard<std::mutex> l(mu_);
                queued_.erase(job.system_id + "/" + job.stem);
                problem_ = "Couldn\xE2\x80\x99t reach TheGamesDB.";
                changed_ = true;
            }
            continue;
        }
        std::string url = base_ + "/v1.1/Games/ByGameName?apikey=" + url_encode(key_) + "&name=" +
                          url_encode(job.title) + "&filter%5Bplatform%5D=" + std::to_string(platform(job.system_id)) +
                          "&fields=players%2Cpublishers%2Cgenres%2Coverview%2Calternates";
        std::string tmp = dir_ + "/.tgdb.json";
        int rc = fetch(url, tmp);
        std::string json = rc == 0 ? read_file(tmp) : "";
        std::remove(tmp.c_str());
        if (rc == 22) {  // 403: a bad key, or the allowance is used up
            std::fprintf(stderr, "spark: thegamesdb: refused (key or allowance)\n");
            give_up(remaining_ == 0 ? "This month\xE2\x80\x99s lookups are used up."
                                    : "TheGamesDB refused the key, or this month\xE2\x80\x99s lookups are used up.");
            continue;
        }
        if (rc != 0) {  // offline: another time
            std::fprintf(stderr, "spark: thegamesdb: %s: curl %d\n", job.title.c_str(), rc);
            std::lock_guard<std::mutex> l(mu_);
            queued_.erase(job.system_id + "/" + job.stem);
            problem_ = "Couldn\xE2\x80\x99t reach TheGamesDB.";
            changed_ = true;
            continue;
        }
        note_allowance(json);
        Hit hit = pick(json, job.title);
        auto join = [](const std::vector<std::string>& ids, const std::map<std::string, std::string>& n, size_t most) {
            std::string out;
            size_t k = 0;
            for (const std::string& id : ids) {
                auto it = n.find(id);
                if (it == n.end() || it->second.empty()) continue;
                if (k++ == most) break;
                if (!out.empty()) out += ", ";
                out += it->second;
            }
            return out;
        };
        hit.info.genre = join(hit.genres, genre_names_, 3);
        hit.info.developer = join(hit.developers, dev_names_, 2);
        hit.info.publisher = join(hit.publishers, pub_names_, 2);
        std::fprintf(stderr, "spark: thegamesdb: %s: %s (%d left)\n", job.title.c_str(),
                     hit.found ? "found" : "not found", int(remaining_));
        std::lock_guard<std::mutex> l(mu_);
        problem_.clear();
        queued_.erase(job.system_id + "/" + job.stem);
        cache_[job.system_id][job.stem] = {hit.found, hit.info};
        std::ofstream f(dir_ + "/tgdb-" + job.system_id + ".tsv", std::ios::binary | std::ios::app);
        const GameInfo& gi = hit.info;
        f << job.stem << '\t' << (hit.found ? "1" : "0") << '\t' << escape(gi.desc) << '\t' << escape(gi.genre) << '\t'
          << gi.year << '\t' << escape(gi.developer) << '\t' << escape(gi.publisher) << '\t' << gi.players << '\n';
        changed_ = true;
    }
}

void TheGamesDB::retry_missing() {
    std::lock_guard<std::mutex> l(mu_);
    DIR* d = opendir(dir_.c_str());
    if (d) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.rfind("tgdb-", 0) != 0 || n.size() < 9 || n.compare(n.size() - 4, 4, ".tsv") != 0) continue;
            if (n == "tgdb-genres.tsv" || n == "tgdb-developers.tsv" || n == "tgdb-publishers.tsv") continue;
            std::string path = dir_ + "/" + n;
            std::map<std::string, std::string> keep;
            {
                std::ifstream f(path, std::ios::binary);
                std::string line;
                while (std::getline(f, line)) {
                    auto c = split_tabs(line);
                    if (c.size() >= 2) keep[c[0]] = c[1] == "1" ? line : "";
                }
            }
            std::ofstream f(path + ".tmp", std::ios::binary);
            for (auto& kv : keep)
                if (!kv.second.empty()) f << kv.second << '\n';
            f.close();
            std::rename((path + ".tmp").c_str(), path.c_str());
        }
        closedir(d);
    }
    cache_.clear();
    loaded_.clear();
    queued_.clear();
    refused_ = false;
    problem_.clear();
    changed_ = true;
}

}  // namespace spark
