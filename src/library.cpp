// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "library.h"

#include "zip.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <fstream>
#include <functional>
#include <unordered_map>

namespace spark {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool iequals(const std::string& a, const std::string& b) { return lower(a) == lower(b); }

std::string ext_of(const std::string& name) {
    size_t dot = name.find_last_of('.');
    size_t slash = name.find_last_of('/');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    return lower(name.substr(dot));
}

std::string base_no_ext(const std::string& path) {
    size_t slash = path.find_last_of('/');
    std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    return dot == std::string::npos ? base : base.substr(0, dot);
}

struct Entry {
    std::string name;
    bool dir;
};

std::vector<Entry> list_dir(const std::string& path) {
    std::vector<Entry> out;
    DIR* d = opendir(path.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;  // ., .., hidden and macOS ._ files
        bool is_dir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN) {
            struct stat st {};
            if (stat((path + "/" + n).c_str(), &st) == 0) is_dir = S_ISDIR(st.st_mode);
        }
        out.push_back({n, is_dir});
    }
    closedir(d);
    return out;
}

const LoadRule* rule_for(const System& s, const std::string& ext) {
    for (const auto& r : s.rules)
        for (const auto& e : r.extensions)
            if (e == ext) return &r;
    return nullptr;
}

std::string xml_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
        }
    }
    return out;
}

}  // namespace

// Core paths, slots and delays follow Zaparoo Core's MiSTer catalog
// (GPL-3.0, github.com/ZaparooProject/zaparoo-core, mister/catalog), which is
// tested against these cores. Folders are matched without regard to case.
const std::vector<System>& Library::systems() {
    static const std::vector<System> list = {
        {"NES", "Nintendo (NES)", "NES", {"NES"}, "_Console/NES", "",
         {{{".nes"}, 'f', 0, 2}}, false, 0xE5484D},
        {"SNES", "Super Nintendo", "SNES", {"SNES"}, "_Console/SNES", "",
         {{{".sfc", ".smc", ".bin", ".bs"}, 'f', 1, 2}}, false, 0x8E7CF0},
        {"Genesis", "Genesis / Mega Drive", "MD", {"Genesis", "MegaDrive"}, "_Console/MegaDrive", "",
         {{{".bin", ".gen", ".md"}, 'f', 1, 1}}, false, 0x3E8BFF},
        {"MasterSystem", "Master System", "SMS", {"SMS"}, "_Console/SMS", "",
         {{{".sms"}, 'f', 1, 1}}, false, 0x2FB5C9},
        {"Gameboy", "Game Boy", "GB", {"GAMEBOY"}, "_Console/Gameboy", "",
         {{{".gb"}, 'f', 1, 2}}, false, 0x7DBE4A},
        {"GameboyColor", "Game Boy Color", "GBC", {"GAMEBOY", "GBC"}, "_Console/Gameboy", "GBC",
         {{{".gbc"}, 'f', 1, 2}}, false, 0x3CC49A},
        {"GBA", "Game Boy Advance", "GBA", {"GBA"}, "_Console/GBA", "",
         {{{".gba"}, 'f', 0, 2}}, false, 0x6C6CF0},
        {"TurboGrafx16", "TurboGrafx-16", "TG16", {"TGFX16"}, "_Console/TurboGrafx16", "",
         {{{".pce", ".bin"}, 'f', 0, 1}}, false, 0xFF8A3D},
        {"PSX", "PlayStation", "PS1", {"PSX"}, "_Console/PSX", "",
         {{{".cue", ".chd"}, 's', 1, 1}, {{".exe"}, 'f', 1, 1}}, false, 0x9AA3D6},
        {"NeoGeo", "Neo Geo", "NEO", {"NEOGEO"}, "_Console/NeoGeo", "",
         {{{".neo"}, 'f', 1, 1}}, false, 0xFFC940},
        {"Atari2600", "Atari 2600", "2600", {"ATARI2600", "Atari2600", "ATARI7800"}, "_Console/Atari7800", "Atari2600",
         {{{".a26"}, 'f', 1, 1}}, false, 0xD9783B},
        {"Arcade", "Arcade", "ARC", {}, "", "", {{{".mra"}, 'f', 0, 0}}, true, 0xFF5CA8},
    };
    return list;
}

Library::Library(std::string root) : root_(std::move(root)) {}

void split_title(const std::string& name, std::string& title, std::string& tags) {
    size_t cut = std::string::npos;
    for (size_t i = 1; i < name.size(); ++i) {
        if ((name[i] == '(' || name[i] == '[') && name[i - 1] == ' ') {
            cut = i;
            break;
        }
    }
    if (cut == std::string::npos) {
        title = name;
        tags.clear();
    } else {
        title = name.substr(0, cut - 1);
        tags = name.substr(cut);
    }
    std::replace(title.begin(), title.end(), '_', ' ');
    while (!title.empty() && title.back() == ' ') title.pop_back();
    if (title.empty()) title = name;
}

int disc_number(const std::string& tags, std::string* rest) {
    std::string low = lower(tags);
    for (const char* word : {"(disc ", "(disk ", "(cd "}) {
        size_t at = low.find(word);
        if (at == std::string::npos) continue;
        size_t p = at + std::strlen(word);
        while (p < low.size() && low[p] == ' ') ++p;
        int n = 0;
        while (p < low.size() && std::isdigit((unsigned char)low[p])) n = n * 10 + (low[p++] - '0');
        if (n <= 0) continue;
        size_t end = low.find(')', p);
        if (end == std::string::npos) continue;
        if (rest) {
            std::string r = tags.substr(0, at) + tags.substr(end + 1);
            // Tidy the gap left behind.
            std::string out;
            for (char c : r)
                if (!(c == ' ' && (out.empty() || out.back() == ' '))) out += c;
            while (!out.empty() && out.back() == ' ') out.pop_back();
            *rest = out;
        }
        return n;
    }
    if (rest) *rest = tags;
    return 0;
}

// Discs of the same game (same system, title and other tags) become one
// game, listed once. `found` is sorted by title.
static void group_discs(std::vector<Game>& found) {
    std::unordered_map<std::string, std::vector<int>> groups;
    std::vector<std::string> order;
    for (int i = 0; i < int(found.size()); ++i) {
        std::string rest;
        if (disc_number(found[i].tags, &rest) <= 0) continue;
        std::string key = std::to_string(found[i].system) + "\t" + lower(found[i].title) + "\t" + lower(rest);
        auto& g = groups[key];
        if (g.empty()) order.push_back(key);
        g.push_back(i);
    }
    std::vector<bool> drop(found.size(), false);
    for (const std::string& key : order) {
        std::vector<int>& g = groups[key];
        if (g.size() < 2) continue;
        std::stable_sort(g.begin(), g.end(), [&](int a, int b) {
            return disc_number(found[a].tags) < disc_number(found[b].tags);
        });
        // Two copies of the same disc (a .cue and a .chd): keep the first.
        std::vector<int> uniq;
        for (int i : g)
            if (uniq.empty() || disc_number(found[i].tags) != disc_number(found[uniq.back()].tags)) uniq.push_back(i);
        if (uniq.size() < 2) continue;
        Game& first = found[uniq[0]];
        for (int i : uniq) first.discs.push_back(found[i].path);
        disc_number(first.tags, &first.tags);
        for (size_t k = 1; k < uniq.size(); ++k) drop[uniq[k]] = true;
    }
    std::vector<Game> out;
    out.reserve(found.size());
    for (int i = 0; i < int(found.size()); ++i)
        if (!drop[i]) out.push_back(std::move(found[i]));
    found = std::move(out);
}

void Library::scan() {
    scanning_ = true;
    found_ = 0;
    std::vector<Game> found;

    auto add = [&](int sys, const std::string& path, const std::string& ext) {
        Game g;
        split_title(base_no_ext(path), g.title, g.tags);
        g.path = path;
        g.ext = ext;
        g.system = sys;
        found.push_back(std::move(g));
        ++found_;
    };

    const auto top = list_dir(games_dir());
    const auto& sys = systems();
    for (int si = 0; si < int(sys.size()); ++si) {
        const System& s = sys[si];
        if (s.arcade) {
            // Arcade games are the .mra files in _Arcade (not its subfolders,
            // which hold alternatives and core files).
            for (const auto& e : list_dir(root_ + "/_Arcade"))
                if (!e.dir && ext_of(e.name) == ".mra") add(si, root_ + "/_Arcade/" + e.name, ".mra");
            continue;
        }
        std::vector<std::string> done;  // folder names already walked for this system
        for (const auto& folder : s.folders) {
            for (const auto& e : top) {
                if (!e.dir || !iequals(e.name, folder)) continue;
                if (std::find(done.begin(), done.end(), lower(e.name)) != done.end()) continue;
                done.push_back(lower(e.name));

                std::function<void(const std::string&, int)> walk = [&](const std::string& dir, int depth) {
                    for (const auto& f : list_dir(dir)) {
                        std::string p = dir + "/" + f.name;
                        if (f.dir) {
                            if (depth < 4) walk(p, depth + 1);
                            continue;
                        }
                        std::string ext = ext_of(f.name);
                        if (ext == ".zip") {
                            std::vector<std::string> inner;
                            if (zip_list(p, inner))
                                for (const auto& n : inner) {
                                    std::string ie = ext_of(n);
                                    if (rule_for(s, ie)) add(si, p + "/" + n, ie);
                                }
                        } else if (rule_for(s, ext)) {
                            add(si, p, ext);
                        }
                    }
                };
                walk(games_dir() + "/" + e.name, 0);
            }
        }
    }

    // Sort by title, ignoring case, so lists read naturally.
    std::stable_sort(found.begin(), found.end(), [](const Game& a, const Game& b) {
        std::string la = lower(a.title), lb = lower(b.title);
        if (la != lb) return la < lb;
        return a.tags < b.tags;
    });
    group_discs(found);
    pending_ = std::move(found);
    has_pending_ = true;
    scanning_ = false;
}

bool Library::apply_scan() {
    if (scanning_ || !has_pending_) return false;
    has_pending_ = false;
    bool same = pending_.size() == games_.size() &&
                std::equal(pending_.begin(), pending_.end(), games_.begin(), [](const Game& a, const Game& b) {
                    return a.path == b.path && a.system == b.system && a.discs == b.discs;
                });
    games_ = std::move(pending_);
    pending_.clear();
    return !same;
}

namespace {
constexpr const char* kCacheHeader = "spark-games 2";
}

bool Library::load_cache(const std::string& spark_dir) {
    std::ifstream f(spark_dir + "/games.cache");
    std::string line;
    if (!f || !std::getline(f, line) || line != kCacheHeader) return false;
    std::unordered_map<std::string, int> sys_by_id;
    for (int i = 0; i < int(systems().size()); ++i) sys_by_id[systems()[i].id] = i;
    std::vector<Game> out;
    while (std::getline(f, line)) {
        // system id \t ext \t path \t title \t tags \t discs (joined by \x1f)
        std::vector<std::string> col;
        size_t start = 0;
        for (;;) {
            size_t tab = line.find('\t', start);
            col.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
            if (tab == std::string::npos) break;
            start = tab + 1;
        }
        if (col.size() != 6) continue;
        auto it = sys_by_id.find(col[0]);
        if (it == sys_by_id.end()) continue;
        Game g;
        g.system = it->second;
        g.ext = col[1];
        g.path = col[2];
        g.title = col[3];
        g.tags = col[4];
        for (size_t s = 0; !col[5].empty() && s <= col[5].size();) {
            size_t e = col[5].find('\x1f', s);
            if (e == std::string::npos) e = col[5].size();
            g.discs.push_back(col[5].substr(s, e - s));
            s = e + 1;
        }
        out.push_back(std::move(g));
    }
    if (out.empty()) return false;
    games_ = std::move(out);
    return true;
}

void Library::save_cache(const std::string& spark_dir) const {
    mkdir(spark_dir.c_str(), 0755);
    std::string tmp = spark_dir + "/games.cache.new";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << kCacheHeader << '\n';
        for (const auto& g : games_) {
            auto bad = [](const std::string& s) { return s.find_first_of("\t\n") != std::string::npos; };
            if (bad(g.path) || bad(g.title) || bad(g.tags)) continue;
            std::string discs;
            for (const std::string& d : g.discs) discs += (discs.empty() ? "" : "\x1f") + d;
            if (bad(discs)) continue;
            f << systems()[g.system].id << '\t' << g.ext << '\t' << g.path << '\t' << g.title << '\t' << g.tags << '\t'
              << discs << '\n';
        }
        if (!f) return;
    }
    std::rename(tmp.c_str(), (spark_dir + "/games.cache").c_str());
}

std::vector<int> Library::games_for(int system) const {
    std::vector<int> out;
    if (hidden(system)) return out;
    for (int i = 0; i < int(games_.size()); ++i)
        if (games_[i].system == system) out.push_back(i);
    return out;
}

int Library::count_for(int system) const {
    return hidden(system) ? 0 : count_all(system);
}

int Library::count_all(int system) const {
    int n = 0;
    for (const auto& g : games_) n += g.system == system;
    return n;
}

int Library::visible_count() const {
    int n = 0;
    for (const auto& g : games_) n += !hidden(g.system);
    return n;
}

void Library::set_hidden(const std::vector<std::string>& ids) {
    hidden_.assign(systems().size(), false);
    for (size_t i = 0; i < systems().size(); ++i)
        for (const auto& id : ids)
            if (systems()[i].id == id) hidden_[i] = true;
}

std::vector<int> Library::all_sorted(bool with_hidden) const {
    std::vector<int> out;
    out.reserve(games_.size());
    for (int i = 0; i < int(games_.size()); ++i)
        if (with_hidden || !hidden(games_[i].system)) out.push_back(i);
    return out;
}

std::string Library::find_core(const System& s) const {
    // "_Console/NES" -> newest "_Console/NES_YYYYMMDD.rbf" (or "NES.rbf").
    size_t slash = s.rbf.find_last_of('/');
    std::string dir = s.rbf.substr(0, slash);
    std::string prefix = lower(s.rbf.substr(slash + 1));
    std::string best;
    for (const auto& e : list_dir(root_ + "/" + dir)) {
        if (e.dir || ext_of(e.name) != ".rbf") continue;
        std::string stem = lower(base_no_ext(e.name));
        if (stem == prefix || stem.rfind(prefix + "_", 0) == 0)
            if (best.empty() || e.name > best) best = e.name;
    }
    if (best.empty()) return "";
    return dir + "/" + base_no_ext(best);
}

std::string Library::prepare_launch(const Game& g, const std::string& temp_dir, std::string& error) const {
    const System& s = systems()[g.system];
    if (s.arcade) return g.path;  // Main loads .mra files directly

    std::string core = find_core(s);
    if (core.empty()) {
        error = "The " + s.name + " core isn\xE2\x80\x99t on the SD card. To install it, run update_all from the "
                "Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).";
        return "";
    }
    const LoadRule* r = rule_for(s, g.ext);
    if (!r) {
        error = "Spark can\xE2\x80\x99t start " + g.ext + " files yet. You can still start this game from MiSTer\xE2\x80\x99s own "
                "menu (press Home).";
        return "";
    }

    std::string mgl = "<mistergamedescription>\n\t<rbf>" + xml_escape(core) + "</rbf>\n";
    if (!s.setname.empty()) mgl += "\t<setname>" + xml_escape(s.setname) + "</setname>\n";
    // Main resolves the path relative to the core's games folder; climbing
    // out to / and back down makes an absolute path work from any folder.
    mgl += "\t<file delay=\"" + std::to_string(r->delay) + "\" type=\"" + std::string(1, r->type) +
           "\" index=\"" + std::to_string(r->index) + "\" path=\"../../../../.." + xml_escape(g.path) + "\"/>\n";
    mgl += "</mistergamedescription>\n";

    mkdir(temp_dir.c_str(), 0755);
    std::string out = temp_dir + "/launch.mgl";
    std::ofstream f(out, std::ios::trunc);
    if (!f || !(f << mgl)) {
        error = "Spark couldn\xE2\x80\x99t get this game ready. Check that the SD card isn\xE2\x80\x99t full.";
        std::fprintf(stderr, "spark: couldn't write %s\n", out.c_str());
        return "";
    }
    return out;
}

namespace {
using Entries = std::vector<std::pair<std::string, std::string>>;

Entries read_entries(const std::string& path) {
    Entries out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        size_t tab = line.find('\t');
        if (tab != std::string::npos) out.emplace_back(line.substr(0, tab), line.substr(tab + 1));
    }
    return out;
}

// Written to a new file and renamed, so a power cut never leaves half a list.
void write_entries(const std::string& spark_dir, const std::string& name, const Entries& entries) {
    mkdir(spark_dir.c_str(), 0755);
    std::string tmp = spark_dir + "/" + name + ".new";
    {
        std::ofstream f(tmp, std::ios::trunc);
        for (const auto& e : entries) f << e.first << '\t' << e.second << '\n';
        if (!f) return;
    }
    std::rename(tmp.c_str(), (spark_dir + "/" + name).c_str());
}
}  // namespace

void Library::load_recent(const std::string& spark_dir) { recent_ = read_entries(spark_dir + "/recent.txt"); }

void Library::load_favorites(const std::string& spark_dir) {
    favorites_ = read_entries(spark_dir + "/favorites.txt");
}

bool Library::is_favorite(const Game& g) const {
    for (const auto& f : favorites_) {
        if (f.second == g.path) return true;
        for (const std::string& d : g.discs)
            if (f.second == d) return true;
    }
    return false;
}

bool Library::toggle_favorite(const Game& g, const std::string& spark_dir) {
    bool was = is_favorite(g);
    if (was)
        favorites_.erase(std::remove_if(favorites_.begin(), favorites_.end(),
                                        [&](const auto& f) {
                                            return f.second == g.path ||
                                                   std::find(g.discs.begin(), g.discs.end(), f.second) != g.discs.end();
                                        }),
                         favorites_.end());
    else
        favorites_.emplace_back(systems()[g.system].id, g.path);
    write_entries(spark_dir, "favorites.txt", favorites_);
    return !was;
}

std::vector<int> Library::favorites() const {
    std::vector<int> out;
    if (favorites_.empty()) return out;
    std::unordered_map<std::string, bool> fav;
    for (const auto& f : favorites_) fav[f.second] = true;
    for (int i = 0; i < int(games_.size()); ++i) {  // games_ is sorted by title
        bool on = fav.count(games_[i].path) > 0;
        for (const std::string& d : games_[i].discs) on = on || fav.count(d);
        if (on && !hidden(games_[i].system)) out.push_back(i);
    }
    return out;
}

void Library::add_recent(const Game& g, const std::string& spark_dir) {
    const std::string& id = systems()[g.system].id;
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(),
                                 [&](const auto& r) { return r.second == g.path; }),
                  recent_.end());
    recent_.insert(recent_.begin(), {id, g.path});
    if (recent_.size() > 20) recent_.resize(20);
    write_entries(spark_dir, "recent.txt", recent_);
}

std::vector<int> Library::recent() const {
    std::unordered_map<std::string, int> by_path;
    for (int i = 0; i < int(games_.size()); ++i) {
        by_path.emplace(games_[i].path, i);
        for (const std::string& d : games_[i].discs) by_path.emplace(d, i);  // played before discs were grouped
    }
    std::vector<int> out;
    for (const auto& r : recent_) {
        auto it = by_path.find(r.second);
        if (it != by_path.end() && !hidden(games_[it->second].system) &&
            std::find(out.begin(), out.end(), it->second) == out.end())
            out.push_back(it->second);
    }
    return out;
}

}  // namespace spark
