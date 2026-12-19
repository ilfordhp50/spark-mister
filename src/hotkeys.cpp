// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hotkeys.h"

#include "settings.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

namespace spark {
namespace {

// Linux input codes (linux/input-event-codes.h), here so the desktop build
// doesn't need the header.
constexpr int kKeyF1 = 59, kKeyF2 = 60, kKeyF12 = 88, kKeyLeftAlt = 56;
constexpr int kBtnSouth = 0x130, kBtnEast = 0x131, kBtnNorth = 0x133, kBtnWest = 0x134, kBtnTL = 0x136,
              kBtnTR = 0x137, kBtnTL2 = 0x138, kBtnTR2 = 0x139, kBtnSelect = 0x13a, kBtnStart = 0x13b;
constexpr int kAbsHat0X = 0x10, kAbsHat0Y = 0x11;
// Main's code for a digital direction of an axis or hat: KEY_EMU + axis * 2
// + (1 for the positive end). Spark's kPadAxis codes use the same layout.
constexpr int kKeyEmu = 0x2ff + 1;

// Main's advancedButtonMap (input.h), 32 of them per file.
struct AdvMap {
    uint32_t button_mask;
    uint16_t output_codes[4];
    uint16_t input_codes[4];
    int32_t autofire_idx;
};
static_assert(sizeof(AdvMap) == 24, "Main's advancedButtonMap is 24 bytes");
constexpr int kAdvMax = 32;

// The keys each action presses: what the cores' savestate_ui reads.
std::vector<int> action_keys(HotAction a) {
    switch (a) {
        case HotAction::Save1: return {kKeyLeftAlt, kKeyF1};
        case HotAction::Load1: return {kKeyF1};
        case HotAction::Save2: return {kKeyLeftAlt, kKeyF2};
        case HotAction::Load2: return {kKeyF2};
        case HotAction::Menu: return {kKeyF12};
        default: return {};
    }
}
bool action_is_save_state(HotAction a) { return a != HotAction::Menu; }

// Cores (Main's core name, as in /tmp/CORENAME) with MiSTer's save state
// code, which takes Alt+F1..F4 / F1..F4. In other cores F keys do other
// things (Genesis: F1 = region), so only the menu hotkey goes there.
const char* kSaveStateCores[] = {"SNES", "NES", "GAMEBOY", "GBA", "SMS", "PSX", "N64", "SGB"};
const char* kOtherCores[] = {"Genesis", "TGFX16", "NEOGEO", "ATARI7800", "MegaCD", "S32X"};

bool is_spark_entry(const AdvMap& m) {
    if (m.button_mask) return false;
    for (int a = 0; a < kHotActions; ++a) {
        std::vector<int> keys = action_keys(HotAction(a));
        bool same = true;
        for (int k = 0; k < 4; ++k) {
            int want = k < int(keys.size()) ? keys[k] : 0;
            if (m.output_codes[k] != want) same = false;
        }
        if (same) return true;
    }
    return false;
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream s;
    s << f.rdbuf();
    out = s.str();
    return true;
}

}  // namespace

const char* hot_action_name(HotAction a) {
    switch (a) {
        case HotAction::Save1: return "Save state, slot 1";
        case HotAction::Load1: return "Load state, slot 1";
        case HotAction::Save2: return "Save state, slot 2";
        case HotAction::Load2: return "Load state, slot 2";
        case HotAction::Menu: return "MiSTer menu";
        default: return "";
    }
}

const char* hot_action_key(HotAction a) {
    switch (a) {
        case HotAction::Save1: return "save1";
        case HotAction::Load1: return "load1";
        case HotAction::Save2: return "save2";
        case HotAction::Load2: return "load2";
        case HotAction::Menu: return "menu";
        default: return "";
    }
}

static const char* pretty(Button b) {
    switch (b) {
        case Button::L: return "L1";
        case Button::R: return "R1";
        default: return button_name(b);
    }
}

std::string combo_text(const Combo& c) {
    std::string s;
    for (Button b : c) s += (s.empty() ? "" : " + ") + std::string(pretty(b));
    return s.empty() ? "Not set" : s;
}

Combo Hotkeys::default_combo(HotAction a) {
    switch (a) {
        case HotAction::Save1: return {Button::Select, Button::R};
        case HotAction::Load1: return {Button::Select, Button::L};
        case HotAction::Save2: return {Button::Select, Button::R2};
        case HotAction::Load2: return {Button::Select, Button::L2};
        case HotAction::Menu: return {Button::Select, Button::Start};
        default: return {};
    }
}

Hotkeys::Hotkeys() {
    for (int a = 0; a < kHotActions; ++a) combos[a] = default_combo(HotAction(a));
}

void Hotkeys::load(const std::string& spark_dir) {
    std::ifstream f(spark_dir + "/hotkeys.ini");
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        for (int a = 0; a < kHotActions; ++a) {
            if (key != hot_action_key(HotAction(a))) continue;
            Combo c;
            std::stringstream ss(val);
            std::string name;
            while (std::getline(ss, name, '+'))
                for (int b = int(Button::Up); b <= int(Button::Select); ++b)
                    if (name == button_name(Button(b))) c.push_back(Button(b));
            if (c.size() >= 2 && c.size() <= 4) combos[a] = c;
            else if (val.empty()) combos[a].clear();  // turned off
        }
    }
}

bool Hotkeys::save(const std::string& spark_dir) const {
    // Written to a new file and renamed, so a power cut never leaves it empty.
    const std::string path = spark_dir + "/hotkeys.ini", tmp = path + ".new";
    {
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) return false;
    f << "# Spark in-game hotkeys: action=Button+Button (empty: off)\n";
    for (int a = 0; a < kHotActions; ++a) {
        f << hot_action_key(HotAction(a)) << "=";
        for (size_t i = 0; i < combos[a].size(); ++i) f << (i ? "+" : "") << button_name(combos[a][i]);
        f << "\n";
    }
    if (!f) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

HotAction Hotkeys::clash(HotAction a, const Combo& c) const {
    std::multiset<Button> want(c.begin(), c.end());
    for (int o = 0; o < kHotActions; ++o)
        if (o != int(a) && std::multiset<Button>(combos[o].begin(), combos[o].end()) == want) return HotAction(o);
    return HotAction::Count;
}

int raw_code_for(Button b, const PadMap* layout) {
    if (layout)
        for (const auto& kv : *layout)
            if (kv.second == b) return kv.first;
    switch (b) {
        case Button::Up: return 0x10000 + kAbsHat0Y * 2;
        case Button::Down: return 0x10000 + kAbsHat0Y * 2 + 1;
        case Button::Left: return 0x10000 + kAbsHat0X * 2;
        case Button::Right: return 0x10000 + kAbsHat0X * 2 + 1;
        case Button::A: return kBtnSouth;
        case Button::B: return kBtnEast;
        case Button::X: return kBtnNorth;
        case Button::Y: return kBtnWest;
        case Button::L: return kBtnTL;
        case Button::R: return kBtnTR;
        case Button::L2: return kBtnTL2;
        case Button::R2: return kBtnTR2;
        case Button::Start: return kBtnStart;
        case Button::Select: return kBtnSelect;
        default: return 0;
    }
}

Button button_for_raw(int code, const PadMap* layout) {
    if (layout) {
        auto f = layout->find(code);
        if (f != layout->end()) return f->second;
    }
    for (int b = int(Button::Up); b <= int(Button::Select); ++b)
        if (raw_code_for(Button(b), nullptr) == code) {
            // A default code the layout gave to another button isn't this one.
            if (layout && layout->count(code)) return Button::None;
            return Button(b);
        }
    return Button::None;
}

int sync_mister_hotkeys(const std::string& root, bool on, const Hotkeys& hk, const std::vector<std::string>& pads,
                        const PadMaps& layouts) {
    const std::string dir = root + "/config/inputs/";
    // Main's names for the controllers: "vid_pid", sometimes with more after
    // it (unique mapping). Connected ones, and any Main has files for.
    std::set<std::string> ids;
    for (std::string p : pads) {
        for (char& c : p)
            if (c == ':') c = '_';
        ids.insert(p);
    }
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            // input_<id>_v<N>.map: Main's own layout for a controller.
            if (n.rfind("input_", 0) != 0 || n.size() < 16) continue;
            size_t v = n.rfind("_v");
            if (v == std::string::npos || n.compare(n.size() - 4, 4, ".map") != 0) continue;
            std::string id = n.substr(6, v - 6);
            if (id.size() >= 9 && id[4] == '_') ids.insert(id);
        }
        closedir(d);
    }
    if (on && !ids.empty()) {
        mkdir((root + "/config").c_str(), 0755);
        mkdir(dir.c_str(), 0755);
    }

    int changed = 0;
    auto do_core = [&](const std::string& core, bool save_states) {
        for (const std::string& id : ids) {
            const std::string path = dir + core + "_advanced_input_" + id + "_v1.map";
            std::string old;
            bool had = read_file(path, old);
            // No advanced file yet, but an old-style one Main converts on
            // first load: leave it to Main.
            struct stat st {};
            if (!had && stat((dir + core + "_input_" + id + "_jk.map").c_str(), &st) == 0) continue;
            if (!had && !on) continue;

            AdvMap maps[kAdvMax] = {};
            std::memcpy(maps, old.data(), std::min(old.size(), sizeof maps));
            // Keep the player's own entries, drop Spark's.
            std::vector<AdvMap> keep;
            for (const AdvMap& m : maps) {
                if (!m.input_codes[0]) break;
                if (!is_spark_entry(m)) keep.push_back(m);
            }
            if (on) {
                // The controller's layout: Spark's (by "vid:pid") if set up.
                std::string vp = id.substr(0, 9);
                vp[4] = ':';
                auto lay = layouts.find(vp);
                const PadMap* layout = lay == layouts.end() ? nullptr : &lay->second;
                for (int a = 0; a < kHotActions; ++a) {
                    if (action_is_save_state(HotAction(a)) && !save_states) continue;
                    const Combo& c = hk.combos[a];
                    if (c.size() < 2 || keep.size() >= size_t(kAdvMax)) continue;
                    AdvMap m{};
                    bool ok = true;
                    for (size_t i = 0; i < c.size() && i < 4; ++i) {
                        int raw = raw_code_for(c[i], layout);
                        if (!raw) ok = false;
                        m.input_codes[i] = uint16_t(raw >= 0x10000 ? kKeyEmu + (raw - 0x10000) : raw);
                    }
                    std::vector<int> keys = action_keys(HotAction(a));
                    for (size_t k = 0; k < keys.size(); ++k) m.output_codes[k] = uint16_t(keys[k]);
                    if (ok) keep.push_back(m);
                }
            }
            if (keep.empty()) {
                if (had && std::remove(path.c_str()) == 0) ++changed;
                continue;
            }
            AdvMap out[kAdvMax] = {};
            for (size_t i = 0; i < keep.size(); ++i) out[i] = keep[i];
            std::string bytes(reinterpret_cast<const char*>(out), sizeof out);
            if (had && bytes == old) continue;
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            f.write(bytes.data(), std::streamsize(bytes.size()));
            if (f) ++changed;
        }
    };
    for (const char* c : kSaveStateCores) do_core(c, true);
    for (const char* c : kOtherCores) do_core(c, false);
    if (changed) std::fprintf(stderr, "spark: hotkeys %s in MiSTer's button maps (%d files)\n", on ? "written" : "removed", changed);
    return changed;
}

}  // namespace spark
