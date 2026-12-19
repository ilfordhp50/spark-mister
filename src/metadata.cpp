// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "metadata.h"
#include "net.h"

#include <fcntl.h>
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
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

#include "artmatch.h"
#include "boxart.h"

extern char** environ;

namespace spark {
namespace {

constexpr long kTableDays = 30;  // libretro tables are downloaded again after this

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

bool write_file(const std::string& path, const std::string& text) {
    std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << text;
        if (!f) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

std::string stem_of(const std::string& path) {
    size_t s = path.find_last_of('/');
    std::string name = s == std::string::npos ? path : path.substr(s + 1);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

std::string dir_of(const std::string& path) {
    size_t s = path.find_last_of('/');
    return s == std::string::npos ? "." : path.substr(0, s);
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

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

// &amp; &lt; &gt; &quot; &apos; &#NN; &#xNN; -> text (UTF-8).
std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        size_t e = s.find(';', i);
        if (e == std::string::npos || e - i > 10) {
            out += s[i];
            continue;
        }
        std::string ent = s.substr(i + 1, e - i - 1);
        unsigned long cp = 0;
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtoul(ent.c_str() + 2, nullptr, 16)
                                                                     : std::strtoul(ent.c_str() + 1, nullptr, 10);
            if (cp == 0 || cp > 0x10FFFF) {
                out += s.substr(i, e - i + 1);
            } else if (cp < 0x80) {
                out += char(cp);
            } else if (cp < 0x800) {
                out += char(0xC0 | (cp >> 6));
                out += char(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += char(0xE0 | (cp >> 12));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            } else {
                out += char(0xF0 | (cp >> 18));
                out += char(0x80 | ((cp >> 12) & 0x3F));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            }
        } else {
            out += s.substr(i, e - i + 1);
        }
        i = e;
    }
    return out;
}

// The text of <tag>...</tag> inside a block, or "".
std::string tag_text(const std::string& block, const std::string& tag) {
    size_t a = block.find("<" + tag);
    while (a != std::string::npos) {
        char after = a + 1 + tag.size() < block.size() ? block[a + 1 + tag.size()] : 0;
        if (after == '>' || after == ' ' || after == '/') break;
        a = block.find("<" + tag, a + 1);
    }
    if (a == std::string::npos) return "";
    size_t open_end = block.find('>', a);
    if (open_end == std::string::npos || block[open_end - 1] == '/') return "";
    size_t b = block.find("</" + tag + ">", open_end);
    if (b == std::string::npos) return "";
    std::string t = block.substr(open_end + 1, b - open_end - 1);
    if (t.rfind("<![CDATA[", 0) == 0 && t.size() >= 12) t = t.substr(9, t.size() - 12);
    else t = unescape(t);
    return trim(t);
}

// Fields from one source over another: only what the first has.
void merge(GameInfo& into, const GameInfo& from) {
    if (!from.desc.empty()) into.desc = from.desc;
    if (!from.genre.empty()) into.genre = from.genre;
    if (!from.year.empty()) into.year = from.year;
    if (!from.developer.empty()) into.developer = from.developer;
    if (!from.publisher.empty()) into.publisher = from.publisher;
    if (!from.players.empty()) into.players = from.players;
}

std::string no_tabs(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

// A table saved on the card: "# <epoch>" then name, year, genre,
// developer, publisher, players separated by tabs.
std::string table_text(const std::map<std::string, GameInfo>& rows) {
    std::ostringstream s;
    s << "# " << long(std::time(nullptr)) << "\n";
    for (auto& r : rows)
        s << no_tabs(r.first) << '\t' << no_tabs(r.second.year) << '\t' << no_tabs(r.second.genre) << '\t'
          << no_tabs(r.second.developer) << '\t' << no_tabs(r.second.publisher) << '\t' << no_tabs(r.second.players)
          << '\n';
    return s.str();
}

bool read_table(const std::string& path, Metadata::Table& out, long* saved) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    if (!std::getline(f, line) || line.rfind("# ", 0) != 0) return false;
    *saved = std::atol(line.c_str() + 2);
    while (std::getline(f, line)) {
        std::vector<std::string> c;
        size_t s = 0;
        for (;;) {
            size_t t = line.find('\t', s);
            c.push_back(line.substr(s, t == std::string::npos ? std::string::npos : t - s));
            if (t == std::string::npos) break;
            s = t + 1;
        }
        if (c.size() < 6 || c[0].empty()) continue;
        GameInfo g;
        g.year = c[1];
        g.genre = c[2];
        g.developer = c[3];
        g.publisher = c[4];
        g.players = c[5];
        out.add(c[0], g);
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------

std::string GameInfo::players_text() const {
    if (players.empty()) return "";
    if (players == "1") return "1 player";
    return players + " players";
}

std::string GameInfo::summary() const {
    std::string s;
    auto add = [&](const std::string& part) {
        if (part.empty()) return;
        if (!s.empty()) s += " \xC2\xB7 ";
        s += part;
    };
    add(year);
    // Just the first genre: "Action, Platform" -> "Action".
    std::string g = genre;
    size_t cut = g.find_first_of(",/;");
    if (cut != std::string::npos) g = trim(g.substr(0, cut));
    add(g);
    add(players_text());
    return s;
}

std::string Metadata::title_key(const std::string& name) {
    std::string k;
    for (const std::string& w : artmatch::parse(name).words) {
        if (!k.empty()) k += ' ';
        k += w;
    }
    return k;
}

void Metadata::Table::add(const std::string& name, const GameInfo& g) {
    auto it = by_name.find(name);
    if (it == by_name.end()) {
        by_name[name] = g;
        std::string k = title_key(name);
        if (!k.empty()) by_title[k].push_back(name);
    } else {
        merge(it->second, g);
    }
}

const GameInfo* Metadata::Table::find(const std::string& stem) const {
    auto it = by_name.find(stem);
    if (it != by_name.end()) return &it->second;
    auto t = by_title.find(title_key(stem));
    if (t == by_title.end() || t->second.empty()) return nullptr;
    // Same title: the same region if there is one, else a release that
    // isn't a beta or a hack, else anything.
    artmatch::Parsed want = artmatch::parse(stem);
    const std::string* best = nullptr;
    int best_score = -1;
    for (const std::string& n : t->second) {
        artmatch::Parsed p = artmatch::parse(n);
        int score = p.odd ? 0 : 2;
        for (const auto& r : p.regions)
            if (std::find(want.regions.begin(), want.regions.end(), r) != want.regions.end()) {
                score += 4;
                break;
            }
        if (score > best_score) {
            best_score = score;
            best = &n;
        }
    }
    return best ? &by_name.at(*best) : nullptr;
}

std::map<std::string, GameInfo> Metadata::parse_gamelist(const std::string& xml) {
    std::map<std::string, GameInfo> out;
    size_t pos = 0;
    for (;;) {
        size_t a = xml.find("<game", pos);
        while (a != std::string::npos && a + 5 < xml.size() && xml[a + 5] != '>' && xml[a + 5] != ' ' &&
               xml[a + 5] != '\n' && xml[a + 5] != '\t' && xml[a + 5] != '\r')
            a = xml.find("<game", a + 1);  // not <gameList>
        if (a == std::string::npos) break;
        size_t b = xml.find("</game>", a);
        if (b == std::string::npos) break;
        std::string block = xml.substr(a, b - a);
        pos = b + 7;
        std::string path = tag_text(block, "path");
        if (path.empty()) continue;
        GameInfo g;
        g.desc = tag_text(block, "desc");
        g.genre = tag_text(block, "genre");
        g.developer = tag_text(block, "developer");
        g.publisher = tag_text(block, "publisher");
        g.players = tag_text(block, "players");
        std::string date = tag_text(block, "releasedate");
        if (date.size() >= 4 && std::all_of(date.begin(), date.begin() + 4, ::isdigit)) g.year = date.substr(0, 4);
        if (g.year == "1970" && date.rfind("19700101", 0) == 0) g.year.clear();  // "no date" in some files
        if (g.players == "0") g.players.clear();
        if (g.empty()) continue;
        out[stem_of(path)] = g;
    }
    return out;
}

std::map<std::string, std::string> Metadata::parse_dat(const std::string& dat, const std::string& field) {
    std::map<std::string, std::string> out;
    std::istringstream in(dat);
    std::string line, name, value;
    bool in_game = false;
    // A value: "quoted text" or a bare word.
    auto value_of = [](const std::string& rest) {
        std::string r = trim(rest);
        if (!r.empty() && r[0] == '"') {
            size_t e = r.find('"', 1);
            return e == std::string::npos ? r.substr(1) : r.substr(1, e - 1);
        }
        size_t e = r.find_first_of(" \t)");
        return e == std::string::npos ? r : r.substr(0, e);
    };
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.rfind("game (", 0) == 0 || t == "game(") {
            in_game = true;
            name.clear();
            value.clear();
            continue;
        }
        if (!in_game) continue;
        if (t == ")") {
            if (!name.empty() && !value.empty()) out[name] = value;
            in_game = false;
            continue;
        }
        size_t sp = t.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        std::string key = t.substr(0, sp);
        if (key == "comment" || (key == "name" && name.empty())) name = value_of(t.substr(sp));
        else if (key == field) value = value_of(t.substr(sp));
    }
    return out;
}

// ---------------------------------------------------------------------------

Metadata::Metadata(std::string spark_dir) : dir_(std::move(spark_dir) + "/meta") {
    mkdir(dir_.c_str(), 0755);
    const char* env = std::getenv("SPARK_META_BASE");
    base_url_ = env && *env ? env : "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat";
}

Metadata::~Metadata() { stop(); }

void Metadata::stop() {
    ++gen_;
    int pid = curl_pid_;
    if (pid > 0) kill(pid, SIGTERM);
    if (thread_.joinable()) thread_.join();
}

void Metadata::start(std::vector<Wanted> games, bool refresh) {
    stop();
    refresh_ = refresh;
    unsigned gen = ++gen_;
    busy_ = true;
    thread_ = std::thread([this, g = std::move(games), gen]() mutable { run(std::move(g), gen); });
}

GameInfo Metadata::get(const std::string& system_id, const std::string& path) const {
    std::string stem = stem_of(path);
    GameInfo g;
    std::lock_guard<std::mutex> l(mu_);
    auto has_facts = [](const GameInfo& i) {
        return !(i.genre.empty() && i.year.empty() && i.developer.empty() && i.publisher.empty() && i.players.empty());
    };
    auto lr = use_libretro_ ? libretro_.find(system_id) : libretro_.end();
    if (lr != libretro_.end())
        if (const GameInfo* f = lr->second.find(stem)) {
            g = *f;
            if (has_facts(*f)) g.facts_from = "libretro";
            if (!f->desc.empty()) g.desc_from = "libretro";
        }
    auto gl = use_gamelists_ ? gamelists_.find(system_id) : gamelists_.end();
    if (gl != gamelists_.end()) {
        const GameInfo* f = nullptr;
        auto e = gl->second.by_name.find(stem);  // gamelists name the exact file
        if (e != gl->second.by_name.end()) f = &e->second;
        else f = gl->second.find(stem);
        if (f) {
            merge(g, *f);
            if (has_facts(*f)) g.facts_from = "your Skraper list";
            if (!f->desc.empty()) g.desc_from = "your Skraper list";
        }
    }
    return g;
}

int Metadata::fetch(const std::string& url, const std::string& dest) {
    auto once = [&](bool insecure) {
        std::vector<std::string> args = {"curl", "-sfL", "--connect-timeout", "8", "--max-time", "60", "-o", dest};
        add_tls_args(args, insecure);
        args.push_back(url);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(&a[0]);
        argv.push_back(nullptr);
        pid_t pid;
        int sp;
        {
            std::lock_guard<std::mutex> env(env_lock());
            sp = posix_spawnp(&pid, "curl", nullptr, nullptr, argv.data(), environ);
        }
        if (sp != 0) return -1;
        curl_pid_ = pid;
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        curl_pid_ = 0;
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    };
    int rc = once(insecure_);
    if ((rc == 60 || rc == 77) && !insecure_) {  // no certificates on this card: as box art does
        insecure_ = true;
        rc = once(true);
    }
    return rc;
}

bool Metadata::load_libretro(const std::string& system_id, Table& out, unsigned gen) {
    const char* sys = BoxArt::libretro_system(system_id);
    if (!sys || system_id == "Arcade") return false;  // MAME's tables are huge; arcade names aren't No-Intro's
    std::string cache = dir_ + "/libretro-" + system_id + ".tsv";
    long saved = 0;
    Table cached;
    bool have = read_table(cache, cached, &saved);
    if (have && !refresh_ && std::time(nullptr) - saved < kTableDays * 86400) {
        out = std::move(cached);
        return true;
    }
    // Download the five tables and put them together.
    static const std::pair<const char*, const char*> parts[] = {
        {"releaseyear", "releaseyear"}, {"genre", "genre"}, {"developer", "developer"},
        {"publisher", "publisher"},     {"maxusers", "users"}};
    std::map<std::string, GameInfo> rows;
    int got = 0, not_there = 0;
    struct Shown {  // what the status line says while this runs
        Metadata* m;
        Shown(Metadata* m, const std::string& id) : m(m) {
            std::lock_guard<std::mutex> l(m->mu_);
            m->downloading_ = id;
        }
        ~Shown() {
            std::lock_guard<std::mutex> l(m->mu_);
            m->downloading_.clear();
        }
    } shown(this, system_id);
    for (auto& p : parts) {
        while (paused_ && gen == gen_) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (gen != gen_) return false;
        std::string tmp = dir_ + "/.download.dat";
        std::string url = base_url_ + "/" + p.first + "/" + url_encode(sys) + ".dat";
        int rc = fetch(url, tmp);
        std::string text = rc == 0 ? read_file(tmp) : "";
        std::remove(tmp.c_str());
        if (rc == 22) ++not_there;  // the database has no such table
        if (rc != 0) {
            std::fprintf(stderr, "spark: game details: %s %s: curl %d\n", system_id.c_str(), p.first, rc);
            continue;
        }
        ++got;
        for (auto& kv : parse_dat(text, p.second)) {
            GameInfo& g = rows[kv.first];
            std::string f = p.first;
            if (f == "releaseyear") g.year = kv.second;
            else if (f == "genre") g.genre = kv.second;
            else if (f == "developer") g.developer = kv.second;
            else if (f == "publisher") g.publisher = kv.second;
            else if (kv.second != "0") g.players = kv.second;
        }
    }
    if (!got && not_there == int(std::size(parts))) {  // nothing for this system: don't ask again for a while
        write_file(cache, table_text(rows));
        return false;
    }
    if (!got) {  // offline: an old table is better than none
        if (have) out = std::move(cached);
        else ++failed_;
        return have;
    }
    write_file(cache, table_text(rows));
    for (auto& r : rows) out.add(r.first, r.second);
    std::fprintf(stderr, "spark: game details: %s: %zu games from libretro's database\n", system_id.c_str(),
                 rows.size());
    return true;
}

void Metadata::run(std::vector<Wanted> games, unsigned gen) {
    std::map<std::string, std::set<std::string>> dirs;  // system id -> folders with its games
    for (auto& w : games) {
        std::string d = dir_of(w.path);
        // A game inside a .zip: the folder the zip is in.
        size_t z = d.find(".zip/");
        if (z == std::string::npos && d.size() > 4 && d.compare(d.size() - 4, 4, ".zip") == 0) z = d.size() - 4;
        if (z != std::string::npos) d = dir_of(d.substr(0, z + 4));
        dirs[w.system_id].insert(d);
    }

    // gamelist.xml files first: they're on the card, so quick.
    for (auto& s : dirs) {
        if (gen != gen_) return;
        Table t;
        int n = 0;
        std::vector<std::string> files = {dir_ + "/" + s.first + ".xml"};
        for (auto& d : s.second) files.push_back(d + "/gamelist.xml");
        for (auto& f : files) {
            std::string xml = read_file(f);
            if (xml.empty()) continue;
            for (auto& kv : parse_gamelist(xml)) {
                t.add(kv.first, kv.second);
                ++n;
            }
        }
        if (n) std::fprintf(stderr, "spark: game details: %s: %d games from gamelist.xml\n", s.first.c_str(), n);
        std::lock_guard<std::mutex> l(mu_);
        gamelists_[s.first] = std::move(t);
        changed_ = true;
    }
    // Then libretro's tables, one system at a time.
    failed_ = 0;
    sys_done_ = 0;
    sys_total_ = int(dirs.size());
    for (auto& s : dirs) {
        if (gen != gen_) return;
        if (!use_libretro_) break;  // switched off in Sources
        Table t;
        bool ok = load_libretro(s.first, t, gen);
        ++sys_done_;
        if (!ok) continue;
        if (gen != gen_) return;
        std::lock_guard<std::mutex> l(mu_);
        libretro_[s.first] = std::move(t);
        changed_ = true;
    }
    if (gen == gen_) busy_ = false;
}

}  // namespace spark
