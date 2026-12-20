// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings.h"

#include <algorithm>
#include <cstdlib>

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <sstream>

namespace spark {

namespace {
const char* kBootLine = "[ -x /media/fat/spark/spark_boot.sh ] && /media/fat/spark/spark_boot.sh # Spark";

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool write_atomic(const std::string& path, const std::string& text) {
    std::string tmp = path + ".new";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << text;
        if (!f) return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) return false;
    sync();
    return true;
}
}  // namespace

void Settings::load(const std::string& spark_dir) {
    std::ifstream f(spark_dir + "/settings.ini");
    std::string line;
    extra_.clear();
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "start_with") {
            if (v == "home" || v == "library" || v == "favorites" || v == "resume") start_with = v;
        } else if (k == "theme") {
            theme = v;
        } else if (k == "hotkeys") {
            hotkeys = v != "0" && v != "off";
        } else if (k == "home_layout") {
            home_layout = v == "hero" ? "hero" : "classic";
        } else if (k == "text_size") {
            large_text = v == "large";
        } else if (k.rfind("core_", 0) == 0 && k.size() > 5) {
            if (!v.empty() && v.size() < 200 && v.find("..") == std::string::npos) cores[k.substr(5)] = v;
        } else if (k == "wallpapers") {
            wallpapers = v != "off";
        } else if (k == "time_zone") {
            time_zone = v.size() < 64 ? v : "";
        } else if (k == "list_view") {
            list_view = v == "covers" ? "covers" : "names";
        } else if (k == "console_art") {
            console_art = v == "lines" ? "lines" : "photos";
        } else if (k == "systems_view") {
            systems_view = (v == "list" || v == "carousel" || v == "shelf" || v == "spotlight" || v == "stripes") ? v : "icons";
        } else if (k == "box_art") {
            box_art = v != "0" && v != "off";
        } else if (k == "screensaver") {
            screensaver_min = std::atoi(v.c_str());
            if (screensaver_min != 0 && screensaver_min != 3 && screensaver_min != 10) screensaver_min = 5;
        } else if (k == "saver_style") {
            if (v == "slideshow" || v == "wall" || v == "clock" || v == "mix") saver_style = v;
        } else if (k == "saver_games") {
            if (!v.empty()) saver_games = v;
        } else if (k == "update_channel") {
            test_builds = v == "test";
        } else if (k == "hidden_systems") {
            hidden_systems.clear();
            std::stringstream ss(v);
            std::string id;
            while (std::getline(ss, id, ','))
                if (!id.empty()) hidden_systems.push_back(id);
        } else if (k == "wiki") {
            wiki = v != "off";
        } else if (k == "tgdb") {
            tgdb = v != "off";
        } else if (k == "art_libretro") {
            art_libretro = v != "off";
        } else if (k == "art_screenscraper") {
            art_ss = v != "off";
        } else if (k == "details_libretro") {
            meta_libretro = v != "off";
        } else if (k == "details_gamelist") {
            meta_gamelist = v != "off";
        } else if (k == "discord") {
            discord = v == "on";
        } else if (k == "radio_volume") {
            radio_volume = std::max(0, std::min(100, std::atoi(v.c_str())));
        } else if (k == "detailed_log") {
            detailed_log = v == "on";
        } else if (k == "radio_in_games") {
            radio_in_games = v == "on";
        } else if (k == "art_style") {
            art_composed = v != "plain";
        } else if (k == "art_guess") {
            art_guess = v == "1" || v == "on";
        } else if (k == "web") {
            web = v != "0" && v != "off";
        } else {
            extra_ += line + "\n";
        }
    }
}

void Settings::save(const std::string& spark_dir) const {
    mkdir(spark_dir.c_str(), 0755);
    std::ostringstream s;
    s << "start_with=" << start_with << "\n"
      << "theme=" << theme << "\n"
      << "box_art=" << (box_art ? 1 : 0) << "\n"
      << "art_guess=" << (art_guess ? 1 : 0) << "\n"
      << "art_style=" << (art_composed ? "composed" : "plain") << "\n"
      << "wiki=" << (wiki ? "on" : "off") << "\n"
      << "tgdb=" << (tgdb ? "on" : "off") << "\n"
      << "art_libretro=" << (art_libretro ? "on" : "off") << "\n"
      << "art_screenscraper=" << (art_ss ? "on" : "off") << "\n"
      << "details_libretro=" << (meta_libretro ? "on" : "off") << "\n"
      << "details_gamelist=" << (meta_gamelist ? "on" : "off") << "\n"
      << "discord=" << (discord ? "on" : "off") << "\n"
      << "radio_volume=" << radio_volume << "\n"
      << "radio_in_games=" << (radio_in_games ? "on" : "off") << "\n"
      << "detailed_log=" << (detailed_log ? "on" : "off") << "\n"
      << "screensaver=" << screensaver_min << "\n"
      << "saver_style=" << saver_style << "\n"
      << "saver_games=" << saver_games << "\n"
      << "update_channel=" << (test_builds ? "test" : "release") << "\n"
      << "hidden_systems=" << [this] {
             std::string j;
             for (const auto& id : hidden_systems) j += (j.empty() ? "" : ",") + id;
             return j;
         }() << "\n"
      << "systems_view=" << systems_view << "\n"
      << "console_art=" << console_art << "\n"
      << "home_layout=" << home_layout << "\n"
      << "list_view=" << list_view << "\n"
      << "time_zone=" << time_zone << "\n"
      << "text_size=" << (large_text ? "large" : "normal") << "\n"
      << "wallpapers=" << (wallpapers ? "on" : "off") << "\n";
    for (const auto& c : cores) s << "core_" << c.first << "=" << c.second << "\n";
    s
      << "hotkeys=" << (hotkeys ? 1 : 0) << "\n"
      << "web=" << (web ? 1 : 0) << "\n"
      << extra_;
    write_atomic(spark_dir + "/settings.ini", s.str());
}

bool boot_start_enabled(const std::string& root) {
    std::ifstream f(root + "/linux/user-startup.sh");
    std::string line;
    while (std::getline(f, line))
        if (line.find("spark_boot.sh") != std::string::npos && trim(line)[0] != '#') return true;
    return false;
}

bool set_boot_start(const std::string& root, bool on) {
    std::string path = root + "/linux/user-startup.sh";
    std::ifstream f(path);
    std::string text, line;
    bool existed = bool(f);
    while (std::getline(f, line))
        if (line.find("spark_boot.sh") == std::string::npos) text += line + "\n";
    if (!existed) text = "#!/bin/sh\n\n";
    if (on) text += std::string(kBootLine) + "\n";
    mkdir((root + "/linux").c_str(), 0755);
    bool ok = write_atomic(path, text);
    if (ok) chmod(path.c_str(), 0755);
    return ok;
}

const char* button_name(Button b) {
    switch (b) {
        case Button::Up: return "Up";
        case Button::Down: return "Down";
        case Button::Left: return "Left";
        case Button::Right: return "Right";
        case Button::A: return "A";
        case Button::B: return "B";
        case Button::X: return "X";
        case Button::Y: return "Y";
        case Button::L: return "L";
        case Button::R: return "R";
        case Button::L2: return "L2";
        case Button::R2: return "R2";
        case Button::Start: return "Start";
        case Button::Select: return "Select";
        default: return "";
    }
}

PadMaps load_pad_maps(const std::string& spark_dir) {
    PadMaps maps;
    std::ifstream f(spark_dir + "/controllers.ini");
    std::string line, section;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = line.substr(1, line.size() - 2);
            continue;
        }
        size_t eq = line.find('=');
        if (section.empty() || eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        if (key.empty() || key.find_first_not_of("0123456789") != std::string::npos) continue;  // name= etc.
        for (int b = int(Button::Up); b <= int(Button::Select); ++b)
            if (val == button_name(Button(b))) maps[section][std::stoi(key)] = Button(b);
    }
    return maps;
}

bool save_pad_maps(const std::string& spark_dir, const PadMaps& maps) {
    mkdir(spark_dir.c_str(), 0755);
    std::ostringstream s;
    s << "# Spark controller layouts: [vendor:product], then input=button.\n"
         "# Made by Settings > Controller setup. Delete this file to go back to the defaults.\n";
    for (const auto& pad : maps) {
        s << "\n[" << pad.first << "]\n";
        for (const auto& kv : pad.second) s << kv.first << "=" << button_name(kv.second) << "\n";
    }
    return write_atomic(spark_dir + "/controllers.ini", s.str());
}

}  // namespace spark
