// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "saves.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>

namespace spark {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

bool ends_with(const std::string& s, const char* tail) {
    size_t n = std::char_traits<char>::length(tail);
    return s.size() > n && lower(s.substr(s.size() - n)) == tail;
}

}  // namespace

const SaveState* SaveInfo::newest() const {
    const SaveState* best = nullptr;
    for (const SaveState& s : states)
        if (!best || s.time > best->time) best = &s;
    return best;
}

std::string SaveIndex::rom_stem(const std::string& path) {
    std::string p = path;
    while (!p.empty() && p.back() == '/') p.pop_back();
    // A file inside a zip ("Game.zip/Game.sfc"): MiSTer names the save after the file.
    size_t slash = p.find_last_of('/');
    std::string name = slash == std::string::npos ? p : p.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0 && name.size() - dot <= 5) name.resize(dot);
    return name;
}

int SaveIndex::split_slot(const std::string& stem, std::string* base) {
    size_t u = stem.find_last_of('_');
    if (u == std::string::npos || u + 2 != stem.size()) return 0;
    char c = stem.back();
    if (c < '1' || c > '4') return 0;
    *base = stem.substr(0, u);
    return c - '0';
}

void SaveIndex::refresh() {
    files_.clear();
    for (const char* top : {"saves", "savestates"}) {
        const bool states = std::string(top) == "savestates";
        std::string tdir = root_ + "/" + top;
        DIR* d = opendir(tdir.c_str());
        if (!d) continue;
        while (dirent* e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            std::string sub = tdir + "/" + e->d_name;
            DIR* sd = opendir(sub.c_str());
            if (!sd) continue;
            std::string core = lower(e->d_name);
            while (dirent* f = readdir(sd)) {
                std::string name = f->d_name;
                if (name[0] == '.') continue;
                std::string stem;
                int slot = 0;
                if (!states && ends_with(name, ".sav")) {
                    stem = name.substr(0, name.size() - 4);
                } else if (states && ends_with(name, ".ss")) {
                    slot = split_slot(name.substr(0, name.size() - 3), &stem);
                    if (!slot) continue;
                } else {
                    continue;
                }
                struct stat st;
                if (stat((sub + "/" + name).c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size == 0) continue;
                files_.emplace(lower(stem), Entry{core, long(st.st_mtime), slot});
            }
            closedir(sd);
        }
        closedir(d);
    }
}

SaveInfo SaveIndex::find(const Game& g, const System& sys) const {
    SaveInfo out;
    // The system's own folder names first ("snes", "psx"...), as MiSTer uses the core's name.
    std::vector<std::string> own = {lower(sys.id)};
    for (const std::string& f : sys.folders) own.push_back(lower(f));
    size_t sl = sys.rbf.find_last_of('/');
    own.push_back(lower(sl == std::string::npos ? sys.rbf : sys.rbf.substr(sl + 1)));
    if (sys.arcade) own.push_back("arcade");
    auto is_own = [&](const std::string& dir) { return std::find(own.begin(), own.end(), dir) != own.end(); };

    std::vector<std::pair<std::string, int>> stems;  // (lower-case name, disc)
    if (g.discs.empty()) stems.push_back({lower(rom_stem(g.path)), -1});
    for (int i = 0; i < int(g.discs.size()); ++i) stems.push_back({lower(rom_stem(g.discs[i])), i});

    for (int pass = 0; pass < 2 && out.empty(); ++pass) {  // the system's folder, else any folder
        for (auto& [stem, disc] : stems) {
            auto range = files_.equal_range(stem);
            for (auto it = range.first; it != range.second; ++it) {
                const Entry& e = it->second;
                if (pass == 0 && !is_own(e.dir)) continue;
                if (e.slot == 0) {
                    out.save_time = std::max(out.save_time, e.time);
                    continue;
                }
                auto have = std::find_if(out.states.begin(), out.states.end(),
                                         [&](const SaveState& s) { return s.slot == e.slot; });
                if (have == out.states.end()) out.states.push_back({e.slot, e.time, disc});
                else if (e.time > have->time) *have = {e.slot, e.time, disc};
            }
        }
    }
    std::sort(out.states.begin(), out.states.end(), [](const SaveState& a, const SaveState& b) { return a.slot < b.slot; });
    return out;
}

}  // namespace spark
