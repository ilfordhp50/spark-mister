// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "screenlook.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace spark {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}
bool read_file(const std::string& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}
bool write_file(const std::string& p, const std::string& data) {
    std::string tmp = p + ".spark-tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << data;
        if (!f.good()) return false;
    }
    return std::rename(tmp.c_str(), p.c_str()) == 0;
}
void mkdirs(const std::string& p) {
    for (size_t i = 1; i <= p.size(); ++i)
        if (i == p.size() || p[i] == '/') mkdir(p.substr(0, i).c_str(), 0755);
}

// Spark's own looks. The lines come from MiSTer's own presets
// (github.com/MiSTer-devel/Presets_MiSTer); the files they name are
// installed by update_all into filters/, gamma/ and shadow_masks/.
struct Builtin { const char* file; const char* name; const char* about; const char* kind; const char* lines; };
const Builtin kBuiltins[] = {
    {"sharp", "Sharp pixels", "Clean square pixels, like an emulator.", "sharp",
     "hfilter=No Interpolation.txt\nvfilter=same\nsfilter=same\ngamma=off\nmaskmode=off\n"},
    {"smooth", "Smooth", "Softened edges, no lines.", "smooth",
     "hfilter=Upscaling - Recommended/GS_Sharpness_085.txt\nvfilter=same\nsfilter=same\ngamma=off\nmaskmode=off\n"},
    {"scanlines", "Scanlines", "Thin dark lines between rows, like an old TV.", "scanlines",
     "hfilter=Upscaling - Recommended/GS_Sharpness_070.txt\nvfilter=Scanlines - Adaptive/SLA_Dk_030_Br_080.txt\n"
     "sfilter=same\ngamma=off\nmaskmode=off\n"},
    {"crt-tv", "CRT TV", "Scanlines, a phosphor stripe pattern and soft glow.", "crt",
     "hfilter=Upscaling - Recommended/GS_Sharpness_045.txt\nvfilter=Scanlines - Adaptive/SLA_Dk_060_Br_080.txt\n"
     "sfilter=same\ngamma=Pure_Gamma/gamma_115.txt\nmask=MG Stripe (Magenta Green).txt\nmaskmode=1x\n"},
    {"arcade", "Arcade monitor", "Bold scanlines and an aperture grille, like a cabinet.", "arcade",
     "hfilter=Upscaling - Recommended/GS_Sharpness_080.txt\nvfilter=Scanlines - Adaptive/SLA_Dk_080_Br_080.txt\n"
     "sfilter=same\ngamma=Contrast_Boost/Contrast_Boost_2.txt\n"
     "mask=Simple (Monochrome)/Aperture Grille (No Scanlines) (1968).txt\nmaskmode=1x\n"},
    {"handheld-lcd", "Handheld LCD", "A fine pixel grid, for Game Boy and friends.", "lcd",
     "hfilter=LCD - General/LCD_Effect_08_H.txt\nvfilter=LCD - General/LCD_Effect_08_V.txt\nsfilter=same\n"
     "gamma=off\nmaskmode=off\n"},
};
const char* kSparkDir = "Spark";  // presets/Spark/

// Are the files a preset names on the card? root/filters, gamma, shadow_masks.
bool preset_installed(const std::string& root, const std::string& lines) {
    std::istringstream in(lines);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#') continue;
        std::string key = lower(trim(line.substr(0, eq))), val = trim(line.substr(eq + 1));
        std::string lv = lower(val);
        if (val.empty() || lv == "same" || lv == "off" || lv == "none") continue;
        std::string dir = key == "gamma" ? "gamma" : key == "mask" ? "shadow_masks"
                        : (key == "hfilter" || key == "vfilter" || key == "sfilter" || key == "ifilter") ? "filters" : "";
        if (!dir.empty() && !exists(root + "/" + dir + "/" + val)) return false;
    }
    return true;
}

// A guess at what a player's own preset looks like, for its preview.
std::string guess_kind(const std::string& lines) {
    std::string l = lower(lines);
    bool mask = l.find("mask=") != std::string::npos && l.find("maskmode=off") == std::string::npos &&
                l.find("mask=off") == std::string::npos;
    if (l.find("lcd") != std::string::npos || l.find("dot matrix") != std::string::npos) return "lcd";
    if (mask) return l.find("arcade") != std::string::npos || l.find("aperture") != std::string::npos ? "arcade" : "crt";
    if (l.find("scanline") != std::string::npos || l.find("sla_") != std::string::npos) return "scanlines";
    if (l.find("no interpolation") != std::string::npos) return "sharp";
    return "smooth";
}

void list_presets(const std::string& base, const std::string& rel, std::vector<std::string>& out, int depth = 0) {
    if (depth > 3) return;
    DIR* d = opendir((base + (rel.empty() ? "" : "/" + rel)).c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        std::string r = rel.empty() ? n : rel + "/" + n;
        struct stat st;
        if (stat((base + "/" + r).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth == 0 && n == kSparkDir) continue;
            list_presets(base, r, out, depth + 1);
        } else if (n.size() > 4 && lower(n.substr(n.size() - 4)) == ".ini") {
            out.push_back(r);
        }
    }
    closedir(d);
}

// MiSTer.ini at the top of the card, matched without caring about case. A
// card without one is fine: MiSTer then uses its defaults for everything.
std::string find_ini(const std::string& root) {
    if (DIR* d = opendir(root.c_str())) {
        std::string found;
        while (dirent* e = readdir(d))
            if (lower(e->d_name) == "mister.ini") found = root + "/" + e->d_name;
        closedir(d);
        if (!found.empty()) return found;
    }
    return root + "/MiSTer.ini";
}

}  // namespace

ScreenLooks::ScreenLooks(std::string root, std::string spark_dir)
    : root_(std::move(root)), spark_dir_(std::move(spark_dir)) {}

void ScreenLooks::load() {
    looks_.clear();
    for (const Builtin& b : kBuiltins) {
        Look l;
        l.name = b.name;
        l.about = b.about;
        l.kind = b.kind;
        l.preset = std::string(kSparkDir) + "/" + b.file + ".ini";
        l.builtin = true;
        l.installed = preset_installed(root_, b.lines);
        looks_.push_back(l);
    }
    std::vector<std::string> own;
    list_presets(root_ + "/presets", "", own);
    std::sort(own.begin(), own.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    for (const std::string& r : own) {
        std::string lines;
        if (!read_file(root_ + "/presets/" + r, lines)) continue;
        Look l;
        std::string base = r.substr(r.find_last_of('/') + 1);
        l.name = base.substr(0, base.size() - 4);
        std::string folder = r.find('/') == std::string::npos ? "" : r.substr(0, r.find_last_of('/'));
        l.about = folder.empty() ? "A preset from your presets folder." : "A preset from presets/" + folder + ".";
        l.preset = r;
        l.kind = guess_kind(lines);
        l.installed = preset_installed(root_, lines);
        looks_.push_back(l);
    }
    Look mine;
    mine.name = "MiSTer\xE2\x80\x99s own setting";
    mine.about = "Whatever you set in MiSTer\xE2\x80\x99s menu (Home, then Video Processing).";
    mine.kind = "own";
    looks_.push_back(mine);

    names_.clear();
    std::ifstream f(spark_dir_ + "/core-names.txt");
    std::string line;
    while (std::getline(f, line)) {
        size_t t = line.find('\t');
        if (t != std::string::npos) names_[line.substr(0, t)] = trim(line.substr(t + 1));
    }
    read_ini();
}

void ScreenLooks::read_ini() {
    chosen_.clear();
    std::string ini;
    if (!read_file(find_ini(root_), ini)) return;
    std::istringstream in(ini);
    std::string line, sec;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            size_t e = line.find(']');
            sec = lower(trim(line.substr(1, e == std::string::npos ? std::string::npos : e - 1)));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (lower(trim(line.substr(0, eq))) == "preset_default") chosen_[sec] = trim(line.substr(eq + 1));
    }
}

std::string ScreenLooks::section(const std::string& system_id, const std::string& rbf) const {
    auto it = names_.find(system_id);
    if (it != names_.end() && !it->second.empty()) return it->second;
    return rbf.substr(rbf.find_last_of('/') + 1);
}

int ScreenLooks::current(const std::string& section) const {
    auto it = chosen_.find(lower(section));
    if (it == chosen_.end()) it = chosen_.find("mister");  // [MiSTer] covers every core
    if (it == chosen_.end() || it->second.empty()) return int(looks_.size()) - 1;
    std::string want = lower(it->second);
    if (want.size() < 4 || want.substr(want.size() - 4) != ".ini") want += ".ini";
    for (int i = 0; i + 1 < int(looks_.size()); ++i)
        if (lower(looks_[i].preset) == want) return i;
    return int(looks_.size()) - 1;
}

bool ScreenLooks::write_builtin(const Look& l) const {
    for (const Builtin& b : kBuiltins)
        if (l.preset == std::string(kSparkDir) + "/" + b.file + ".ini") {
            mkdirs(root_ + "/presets/" + kSparkDir);
            std::string body = std::string("# ") + b.name + ", written by Spark. Lines from MiSTer's own presets.\n" + b.lines;
            std::string path = root_ + "/presets/" + l.preset, have;
            if (read_file(path, have) && have == body) return true;
            return write_file(path, body);
        }
    return true;
}

void ScreenLooks::move_saved(const std::string& section, bool restore) const {
    std::string back = spark_dir_ + "/backup/video";
    for (const char* kind : {"_scaler.cfg", "_gamma.cfg", "_shmask.cfg"}) {
        std::string name = section + kind, live = root_ + "/config/" + name, kept = back + "/" + name;
        if (restore) {
            if (exists(kept) && !exists(live) && std::rename(kept.c_str(), live.c_str()) == 0)
                std::fprintf(stderr, "spark: filters: put back config/%s\n", name.c_str());
        } else if (exists(live)) {
            mkdirs(back);
            if (std::rename(live.c_str(), kept.c_str()) == 0)
                std::fprintf(stderr, "spark: filters: moved config/%s to spark/backup/video\n", name.c_str());
        }
    }
}

bool ScreenLooks::apply(const std::vector<std::string>& sections, int look, std::string& error) {
    if (look < 0 || look >= int(looks_.size()) || sections.empty()) return false;
    const Look& l = looks_[look];
    if (l.builtin && !write_builtin(l)) {
        error = "Spark couldn\xE2\x80\x99t write to the presets folder. Check that the SD card isn\xE2\x80\x99t full.";
        return false;
    }
    std::string ini;
    const std::string ini_path = find_ini(root_);
    bool had = read_file(ini_path, ini);
    if (!had) {
        // No MiSTer.ini: start one with only Spark's lines. MiSTer keeps its
        // defaults for everything not in it.
        if (l.preset.empty()) {  // MiSTer's own setting: nothing to take out
            for (const std::string& s : sections) move_saved(s, true);
            read_ini();
            return true;
        }
        ini = "; Started by Spark for its Filters setting. MiSTer uses its defaults for everything else.\n";
        std::fprintf(stderr, "spark: filters: no MiSTer.ini on the card, starting one\n");
    }
    std::string nl = ini.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    // Split into lines, then edit each section in place, or add it at the end.
    std::vector<std::string> lines;
    {
        std::istringstream in(ini);
        std::string s;
        while (std::getline(in, s)) {
            if (!s.empty() && s.back() == '\r') s.pop_back();
            lines.push_back(s);
        }
    }
    for (const std::string& want : sections) {
        std::string w = lower(want);
        int start = -1, end = int(lines.size());
        for (int i = 0; i < int(lines.size()); ++i) {
            std::string t = trim(lines[i]);
            if (t.empty() || t[0] != '[') continue;
            if (start >= 0) { end = i; break; }
            size_t e = t.find(']');
            if (lower(trim(t.substr(1, e == std::string::npos ? std::string::npos : e - 1))) == w) start = i;
        }
        std::string value = l.preset;  // "" = MiSTer's own: remove the line
        if (start >= 0) {
            bool done = false;
            for (int i = end - 1; i > start; --i) {
                std::string t = trim(lines[i]);
                size_t eq = t.find('=');
                if (eq == std::string::npos || lower(trim(t.substr(0, eq))) != "preset_default") continue;
                if (value.empty() || done) lines.erase(lines.begin() + i), --end;
                else lines[i] = "preset_default=" + value, done = true;
            }
            if (!value.empty() && !done) {
                int at = end;  // after the section's last non-blank line
                while (at - 1 > start && trim(lines[at - 1]).empty()) --at;
                lines.insert(lines.begin() + at, "preset_default=" + value);
            }
        } else if (!value.empty()) {
            if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
            lines.push_back("[" + want + "]");
            lines.push_back("preset_default=" + value);
        }
        move_saved(want, value.empty());
    }
    std::string out;
    for (const std::string& s : lines) out += s + nl;
    mkdirs(spark_dir_ + "/backup");
    if (had) write_file(spark_dir_ + "/backup/MiSTer.ini", ini);
    if (!write_file(ini_path, out)) {
        error = "Spark couldn\xE2\x80\x99t save MiSTer.ini. Check that the SD card isn\xE2\x80\x99t full.";
        return false;
    }
    std::string list;
    for (const std::string& s : sections) list += (list.empty() ? "" : ", ") + s;
    std::fprintf(stderr, "spark: filters: %s for %s\n", l.name.c_str(), list.c_str());
    read_ini();
    return true;
}

void ScreenLooks::learn(const std::string& system_id, const std::string& core) {
    if (system_id.empty() || core.empty() || core == "MENU") return;
    auto it = names_.find(system_id);
    if (it != names_.end() && it->second == core) return;
    names_[system_id] = core;
    std::string out;
    for (const auto& kv : names_) out += kv.first + "\t" + kv.second + "\n";
    write_file(spark_dir_ + "/core-names.txt", out);
}

}  // namespace spark
