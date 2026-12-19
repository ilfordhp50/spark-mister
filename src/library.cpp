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

// Neo Geo romsets.xml: set name -> the game's full name, e.g. mslug -> "Metal Slug".
std::unordered_map<std::string, std::string> neogeo_names(const std::string& dir) {
    std::unordered_map<std::string, std::string> out;
    std::ifstream f(dir + "/romsets.xml");
    std::string line;
    auto attr = [](const std::string& tag, const char* key) {
        std::string k = std::string(key) + "=\"";
        size_t a = tag.find(k);
        if (a == std::string::npos) return std::string();
        a += k.size();
        size_t b = tag.find('"', a);
        return b == std::string::npos ? std::string() : tag.substr(a, b - a);
    };
    auto unescape = [](std::string s) {
        const std::pair<const char*, const char*> ents[] = {{"&amp;", "&"}, {"&apos;", "'"}, {"&quot;", "\""},
                                                            {"&lt;", "<"}, {"&gt;", ">"}};
        for (const auto& e : ents)
            for (size_t p; (p = s.find(e.first)) != std::string::npos;) s.replace(p, std::strlen(e.first), e.second);
        return s;
    };
    while (std::getline(f, line)) {
        size_t r = line.find("<romset");
        if (r == std::string::npos) continue;
        std::string tag = line.substr(r);
        std::string name = attr(tag, "name"), alt = attr(tag, "altname");
        if (alt.empty()) continue;
        for (size_t a = 0; a <= name.size();) {  // "samsho2,samsh2a": each name of the set
            size_t c = name.find(',', a);
            if (c == std::string::npos) c = name.size();
            if (c > a) out[lower(name.substr(a, c - a))] = unescape(alt);
            a = c + 1;
        }
    }
    return out;
}

// A folder holding one Neo Geo romset: files only (no .neo games or zips in it),
// or MiSTer's own markers for a set.
bool neogeo_set_folder(const std::string& dir) {
    bool any = false;
    for (const auto& f : list_dir(dir)) {
        std::string n = lower(f.name);
        if (n == "romset.xml" || n == "crom0" || n == "prom") return true;
        if (f.dir) return false;
        std::string e = ext_of(n);
        if (e == ".neo" || e == ".zip") return false;
        any = true;
    }
    return any;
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

                // Neo Geo games can also be romsets: a folder or a zip of
                // MAME-style files, named by romsets.xml.
                const bool neo = s.id == "NeoGeo";
                std::unordered_map<std::string, std::string> neo_names;
                if (neo) neo_names = neogeo_names(games_dir() + "/" + e.name);
                auto add_set = [&](const std::string& p, const std::string& set, const std::string& ext) {
                    std::string low = lower(set);
                    if (low == "neogeo" || low == "bios") return;  // the BIOS, not a game
                    auto n = neo_names.find(low);
                    add(si, p, ext);
                    Game& g = found.back();
                    split_title(n != neo_names.end() ? n->second : set, g.title, g.tags);
                };
                std::function<void(const std::string&, int)> walk = [&](const std::string& dir, int depth) {
                    for (const auto& f : list_dir(dir)) {
                        std::string p = dir + "/" + f.name;
                        if (f.dir) {
                            if (neo && neogeo_set_folder(p)) add_set(p, f.name, "/");
                            else if (depth < 4) walk(p, depth + 1);
                            continue;
                        }
                        std::string ext = ext_of(f.name);
                        if (ext == ".zip") {
                            std::vector<std::string> inner;
                            if (zip_list(p, inner)) {
                                bool listed = false;
                                for (const auto& n : inner) {
                                    std::string ie = ext_of(n);
                                    if (rule_for(s, ie)) {
                                        add(si, p + "/" + n, ie);
                                        listed = true;
                                    }
                                }
                                if (neo && !listed && !inner.empty()) add_set(p, base_no_ext(f.name), ".zip");
                            }
                        } else if (neo && ext == ".neo") {
                            add_set(p, base_no_ext(f.name), ext);  // named by romsets.xml too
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

namespace {
const CoreInfo kCores[] = {
    // Computers
    {"ao486", "PC (486)", "IBM-compatible \xC2\xB7 1989", 'c', ""},
    {"Minimig", "Amiga", "Commodore \xC2\xB7 1985", 'c', ""},
    {"Amiga", "Amiga", "Commodore \xC2\xB7 1985", 'c', ""},
    {"C64", "Commodore 64", "Commodore \xC2\xB7 1982", 'c', ""},
    {"C16", "Commodore 16 / Plus/4", "Commodore \xC2\xB7 1984", 'c', ""},
    {"C128", "Commodore 128", "Commodore \xC2\xB7 1985", 'c', ""},
    {"VIC20", "VIC-20", "Commodore \xC2\xB7 1980", 'c', ""},
    {"PET2001", "PET", "Commodore \xC2\xB7 1977", 'c', ""},
    {"AtariST", "Atari ST", "Atari \xC2\xB7 1985", 'c', ""},
    {"Atari800", "Atari 800", "Atari \xC2\xB7 1979", 'c', ""},
    {"Apple-II", "Apple II", "Apple \xC2\xB7 1977", 'c', ""},
    {"Apple-I", "Apple I", "Apple \xC2\xB7 1976", 'c', ""},
    {"MacPlus", "Macintosh Plus", "Apple \xC2\xB7 1986", 'c', ""},
    {"MSX", "MSX", "Microsoft \xC2\xB7 1983", 'c', ""},
    {"MSX1", "MSX", "Microsoft \xC2\xB7 1983", 'c', ""},
    {"ZX-Spectrum", "ZX Spectrum", "Sinclair \xC2\xB7 1982", 'c', ""},
    {"ZXNext", "ZX Spectrum Next", "SpecNext \xC2\xB7 2020", 'c', ""},
    {"ZX81", "ZX81", "Sinclair \xC2\xB7 1981", 'c', ""},
    {"QL", "QL", "Sinclair \xC2\xB7 1984", 'c', ""},
    {"Amstrad", "Amstrad CPC", "Amstrad \xC2\xB7 1984", 'c', ""},
    {"Amstrad-PCW", "Amstrad PCW", "Amstrad \xC2\xB7 1985", 'c', ""},
    {"BBCMicro", "BBC Micro", "Acorn \xC2\xB7 1981", 'c', ""},
    {"AcornElectron", "Acorn Electron", "Acorn \xC2\xB7 1983", 'c', ""},
    {"Archie", "Archimedes", "Acorn \xC2\xB7 1987", 'c', ""},
    {"X68000", "X68000", "Sharp \xC2\xB7 1987", 'c', ""},
    {"TRS-80", "TRS-80", "Tandy \xC2\xB7 1977", 'c', ""},
    {"CoCo2", "Color Computer 2", "Tandy \xC2\xB7 1983", 'c', ""},
    {"CoCo3", "Color Computer 3", "Tandy \xC2\xB7 1986", 'c', ""},
    {"TI-99_4A", "TI-99/4A", "Texas Instruments \xC2\xB7 1981", 'c', ""},
    {"SAMCoupe", "SAM Coup\xC3\xA9", "MGT \xC2\xB7 1989", 'c', ""},
    {"Oric", "Oric", "Tangerine \xC2\xB7 1983", 'c', ""},
    {"Aquarius", "Aquarius", "Mattel \xC2\xB7 1983", 'c', ""},
    {"Jupiter", "Jupiter Ace", "Jupiter Cantab \xC2\xB7 1982", 'c', ""},
    {"EDSAC", "EDSAC", "Cambridge \xC2\xB7 1949", 'c', ""},
    {"PDP1", "PDP-1", "DEC \xC2\xB7 1959", 'c', ""},
    {"Altair8800", "Altair 8800", "MITS \xC2\xB7 1975", 'c', ""},
    {"Lynx48", "Lynx", "Camputers \xC2\xB7 1983", 'c', ""},
    {"Laser310", "Laser 310", "VTech \xC2\xB7 1985", 'c', ""},
    {"PC8801", "PC-8801", "NEC \xC2\xB7 1981", 'c', ""},
    {"PCXT", "PC XT", "IBM \xC2\xB7 1983", 'c', ""},
    {"Tatung", "Einstein", "Tatung \xC2\xB7 1984", 'c', ""},
    {"Sharp-MZ", "MZ series", "Sharp \xC2\xB7 1978", 'c', ""},
    {"SVI328", "SV-328", "Spectravideo \xC2\xB7 1983", 'c', ""},
    {"Vector-06C", "Vector-06C", "Vector \xC2\xB7 1987", 'c', ""},
    // Consoles
    {"NES", "Nintendo (NES)", "Nintendo \xC2\xB7 1985", 'k', "NES"},
    {"SNES", "Super Nintendo", "Nintendo \xC2\xB7 1991", 'k', "SNES"},
    {"N64", "Nintendo 64", "Nintendo \xC2\xB7 1996", 'k', ""},
    {"MegaDrive", "Genesis / Mega Drive", "Sega \xC2\xB7 1989", 'k', "Genesis"},
    {"Genesis", "Genesis / Mega Drive", "Sega \xC2\xB7 1989", 'k', "Genesis"},
    {"MegaCD", "Sega CD / Mega CD", "Sega \xC2\xB7 1991", 'k', ""},
    {"S32X", "32X", "Sega \xC2\xB7 1994", 'k', ""},
    {"Saturn", "Saturn", "Sega \xC2\xB7 1994", 'k', ""},
    {"SMS", "Master System", "Sega \xC2\xB7 1986", 'k', "MasterSystem"},
    {"SG1000", "SG-1000", "Sega \xC2\xB7 1983", 'k', ""},
    {"TurboGrafx16", "TurboGrafx-16", "NEC \xC2\xB7 1989", 'k', "TurboGrafx16"},
    {"PSX", "PlayStation", "Sony \xC2\xB7 1995", 'k', "PSX"},
    {"NeoGeo", "Neo Geo", "SNK \xC2\xB7 1990", 'k', "NeoGeo"},
    {"Atari7800", "Atari 7800 / 2600", "Atari \xC2\xB7 1986", 'k', "Atari2600"},
    {"Atari2600", "Atari 2600", "Atari \xC2\xB7 1977", 'k', "Atari2600"},
    {"Atari5200", "Atari 5200", "Atari \xC2\xB7 1982", 'k', ""},
    {"Jaguar", "Jaguar", "Atari \xC2\xB7 1993", 'k', ""},
    {"ColecoVision", "ColecoVision", "Coleco \xC2\xB7 1982", 'k', ""},
    {"Intellivision", "Intellivision", "Mattel \xC2\xB7 1979", 'k', ""},
    {"Vectrex", "Vectrex", "GCE \xC2\xB7 1982", 'k', ""},
    {"Odyssey2", "Odyssey\xC2\xB2", "Magnavox \xC2\xB7 1978", 'k', ""},
    {"ChannelF", "Channel F", "Fairchild \xC2\xB7 1976", 'k', ""},
    {"Astrocade", "Astrocade", "Bally \xC2\xB7 1978", 'k', ""},
    {"CDi", "CD-i", "Philips \xC2\xB7 1991", 'k', ""},
    {"Arcadia", "Arcadia 2001", "Emerson \xC2\xB7 1982", 'k', ""},
    {"CreatiVision", "CreatiVision", "VTech \xC2\xB7 1981", 'k', ""},
    {"VC4000", "VC 4000", "Interton \xC2\xB7 1978", 'k', ""},
    {"PCFX", "PC-FX", "NEC \xC2\xB7 1994", 'k', ""},
    // Handhelds
    {"Gameboy", "Game Boy / Color", "Nintendo \xC2\xB7 1989", 'h', "Gameboy"},
    {"Gameboy2P", "Game Boy, 2 players", "Nintendo \xC2\xB7 1989", 'h', "Gameboy"},
    {"GBA", "Game Boy Advance", "Nintendo \xC2\xB7 2001", 'h', "GBA"},
    {"GBA2P", "GBA, 2 players", "Nintendo \xC2\xB7 2001", 'h', "GBA"},
    {"GameNWatch", "Game & Watch", "Nintendo \xC2\xB7 1980", 'h', ""},
    {"PokemonMini", "Pok\xC3\xA9mon mini", "Nintendo \xC2\xB7 2001", 'h', ""},
    {"WonderSwan", "WonderSwan", "Bandai \xC2\xB7 1999", 'h', ""},
    {"AtariLynx", "Lynx", "Atari \xC2\xB7 1989", 'h', ""},
    {"SuperVision", "Supervision", "Watara \xC2\xB7 1992", 'h', ""},
    {"MegaDuck", "Mega Duck", "Welback \xC2\xB7 1993", 'h', ""},
    {"GameGear", "Game Gear", "Sega \xC2\xB7 1990", 'h', ""},
    // Other
    {"Chess", "Chess", "", 'o', ""},
    {"Life", "Game of Life", "", 'o', ""},
    {"Galaga", "Galaga", "Namco \xC2\xB7 1981", 'o', ""},
};

// "SNES_20261108" -> base "SNES", date "2026-11-08"; "SNES_unstable_20261201_ab12" works too.
void split_core_name(const std::string& stem, std::string* base, std::string* date) {
    *base = stem;
    date->clear();
    for (size_t i = 0; i < stem.size(); ++i) {
        if (stem[i] != '_') continue;
        std::string rest = stem.substr(i + 1);
        bool digits = rest.size() >= 8 && std::all_of(rest.begin(), rest.begin() + 8, ::isdigit);
        if (digits || lower(rest).rfind("unstable", 0) == 0) {
            *base = stem.substr(0, i);
            size_t d = digits ? i + 1 : stem.find('_', i + 1);
            while (d != std::string::npos && d + 8 <= stem.size()) {
                if (std::all_of(stem.begin() + d, stem.begin() + d + 8, ::isdigit)) {
                    *date = stem.substr(d, 4) + "-" + stem.substr(d + 4, 2) + "-" + stem.substr(d + 6, 2);
                    break;
                }
                d = stem.find('_', d);
                if (d != std::string::npos) ++d;
            }
            return;
        }
    }
}

void add_cores(const std::string& root, const std::string& dir, std::vector<CoreFile>& out) {
    for (const auto& e : list_dir(root + "/" + dir)) {
        if (e.dir || ext_of(e.name) != ".rbf") continue;
        CoreFile c;
        c.file = e.name;
        c.folder = dir;
        c.rel = dir + "/" + base_no_ext(e.name);
        split_core_name(base_no_ext(e.name), &c.base, &c.date);
        out.push_back(c);
    }
}

bool newer(const CoreFile& a, const CoreFile& b) {
    if (a.date != b.date) return a.date > b.date;
    return a.file > b.file;
}
}  // namespace

const CoreInfo* core_info(const std::string& base) {
    std::string b = lower(base);
    for (const CoreInfo& c : kCores)
        if (lower(c.base) == b) return &c;
    return nullptr;
}

std::vector<CoreFile> Library::cores_for(int system) const {
    std::vector<CoreFile> out;
    if (system < 0 || system >= int(systems().size()) || systems()[system].arcade) return out;
    const System& s = systems()[system];
    size_t slash = s.rbf.find_last_of('/');
    std::string prefix = lower(s.rbf.substr(slash + 1));
    std::vector<CoreFile> all;
    add_cores(root_, s.rbf.substr(0, slash), all);
    add_cores(root_, "_Unstable", all);
    add_cores(root_, "_Alternative", all);
    for (const auto& e : list_dir(root_ + "/_Alternative"))
        if (e.dir) add_cores(root_, "_Alternative/" + e.name, all);
    for (const CoreFile& c : all)
        if (lower(c.base).rfind(prefix, 0) == 0) out.push_back(c);
    std::sort(out.begin(), out.end(), newer);
    return out;
}

std::vector<CoreFile> Library::all_cores() const {
    std::vector<CoreFile> all;
    for (const char* d : {"_Computer", "_Console", "_Other", "_Utility"}) add_cores(root_, d, all);
    std::sort(all.begin(), all.end(), newer);
    std::vector<CoreFile> out;
    for (const CoreFile& c : all) {
        if (lower(c.base) == "menu") continue;
        bool seen = false;
        for (const CoreFile& o : out) seen = seen || lower(o.base) == lower(c.base);
        if (!seen) out.push_back(c);
    }
    return out;
}

std::string Library::chosen_core(int system) const {
    if (system < 0 || system >= int(systems().size())) return "";
    auto it = core_choice_.find(systems()[system].id);
    if (it == core_choice_.end()) return "";
    struct stat st{};
    if (stat((root_ + "/" + it->second + ".rbf").c_str(), &st) != 0) return "";
    return it->second;
}

std::string Library::newest_core(int system) const {
    if (system < 0 || system >= int(systems().size()) || systems()[system].arcade) return "";
    return find_core(systems()[system]);
}

std::string Library::core_in_use(int system) const {
    if (system < 0 || system >= int(systems().size()) || systems()[system].arcade) return "";
    std::string c = chosen_core(system);
    return c.empty() ? find_core(systems()[system]) : c;
}

std::string Library::prepare_core(const CoreFile& c, const std::string& temp_dir, std::string& error) const {
    std::string mgl = "<mistergamedescription>\n\t<rbf>" + xml_escape(c.rel) + "</rbf>\n</mistergamedescription>\n";
    mkdir(temp_dir.c_str(), 0755);
    std::string out = temp_dir + "/launch.mgl";
    std::ofstream f(out, std::ios::trunc);
    if (!f || !(f << mgl)) {
        error = "Spark couldn\xE2\x80\x99t get this core ready. Check that the SD card isn\xE2\x80\x99t full.";
        return "";
    }
    return out;
}

std::string Library::prepare_launch(const Game& g, const std::string& temp_dir, std::string& error) const {
    const System& s = systems()[g.system];
    if (s.arcade) return g.path;  // Main loads .mra files directly

    std::string core = chosen_core(g.system);
    if (core.empty()) core = find_core(s);
    if (core.empty()) {
        error = "The " + s.name + " core isn\xE2\x80\x99t on the SD card. To install it, run update_all from the "
                "Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).";
        return "";
    }
    // A Neo Geo romset (a folder or a zip) loads through the same slot as .neo.
    const LoadRule* r = rule_for(s, (g.ext == "/" || g.ext == ".zip") && s.id == "NeoGeo" ? ".neo" : g.ext);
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
bool exists(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

std::string lc(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

// Main's has_name: a romset's name may be a comma list of set names.
bool set_named(const std::string& names, const std::string& set) {
    if (names.find(',') == std::string::npos) return lc(names) == lc(set);
    return ("," + lc(names) + ",").find("," + lc(set) + ",") != std::string::npos;
}

std::string attr(const std::string& tag, const char* name) {
    std::string key = std::string(name) + "=\"";
    size_t at = 0;
    while ((at = tag.find(key, at)) != std::string::npos) {
        if (at == 0 || std::isspace((unsigned char)tag[at - 1])) {
            size_t b = at + key.size(), e = tag.find('"', b);
            return e == std::string::npos ? "" : tag.substr(b, e - b);
        }
        at += key.size();
    }
    return "";
}
}  // namespace

NeoCheck neogeo_check(const std::string& game_path, const std::string& neogeo_dir) {
    NeoCheck c;
    std::string path = game_path;
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    bool zip = path.size() > 4 && lc(path.substr(path.size() - 4)) == ".zip";
    struct stat st{};
    bool folder = !zip && stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    if (!zip && !folder) return c;                                                    // a .neo file
    if (folder && exists(path + "/crom0") && exists(path + "/prom")) return c;        // Darksoft pack
    c.romset = true;
    size_t slash = path.rfind('/');
    c.set = path.substr(slash + 1);
    if (zip) c.set.resize(c.set.size() - 4);

    std::string parent = slash == std::string::npos ? "." : path.substr(0, slash);
    c.xml = path + "/romset.xml";
    if (!folder || !exists(c.xml)) {
        c.xml = parent + "/romsets.xml";
        if (!exists(c.xml)) c.xml = neogeo_dir + "/romsets.xml";
    }
    if (exists(neogeo_dir + "/uni-bios.rom")) c.bios = "uni-bios.rom";
    else c.bios = std::string("neo-epo.sp1 (console mode") + (exists(neogeo_dir + "/neo-epo.sp1") ? "" : ", missing") +
                  ") or sp-s2.sp1 (arcade mode" + (exists(neogeo_dir + "/sp-s2.sp1") ? "" : ", missing") + ")";

    std::ifstream f(c.xml, std::ios::binary);
    if (!f) return c;
    c.xml_found = true;
    std::string x((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    for (size_t a; (a = x.find("<!--")) != std::string::npos;) {  // comments can hold sample tags
        size_t b = x.find("-->", a);
        x.erase(a, b == std::string::npos ? std::string::npos : b + 3 - a);
    }
    bool many = x.find("<romsets") != std::string::npos;

    std::vector<std::string> files;
    size_t at = 0;
    while ((at = x.find("<romset", at)) != std::string::npos) {
        size_t end = x.find('>', at);
        if (end == std::string::npos) break;
        if (x.compare(at, 8, "<romsets") == 0) { at = end; continue; }
        std::string tag = x.substr(at, end - at);
        at = end;
        if (many && !set_named(attr(tag, "name"), c.set)) continue;
        c.in_xml = true;
        if (tag.back() == '/') break;  // <romset .../>: no file list
        size_t close = x.find("</romset>", at);
        std::string body = x.substr(at, close == std::string::npos ? std::string::npos : close - at);
        for (size_t p = 0; (p = body.find("<file", p)) != std::string::npos; ++p) {
            size_t e = body.find('>', p);
            std::string n = attr(body.substr(p, e == std::string::npos ? std::string::npos : e - p), "name");
            if (!n.empty()) files.push_back(n);
        }
        break;
    }
    c.listed = int(files.size());

    std::vector<std::string> inside;
    if (zip) zip_list(path, inside);
    for (const std::string& name : files) {
        // Main's make_path: each "../" climbs out of the set (out of the zip too).
        std::string base = path, n = name;
        bool climbed = false;
        while (n.compare(0, 3, "../") == 0) {
            n.erase(0, 3);
            size_t s2 = base.rfind('/');
            if (s2 != std::string::npos) base.resize(s2);
            climbed = true;
        }
        bool ok;
        if (zip && !climbed) ok = std::find(inside.begin(), inside.end(), n) != inside.end();
        else ok = exists(base + "/" + n);
        if (!ok) c.missing.push_back(name);
    }
    return c;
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
