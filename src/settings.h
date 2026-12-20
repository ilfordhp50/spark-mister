// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "platform.h"

#include <map>
#include <string>
#include <vector>

namespace spark {

// The player's choices, kept in <spark_dir>/settings.ini as key=value lines.
// Unknown keys are kept as they are, so an older Spark doesn't drop newer
// settings.
struct Settings {
    // What Spark shows after the logo: home, library (All games),
    // favorites, or resume (start the last game played).
    std::string start_with = "home";
    std::string theme = "midnight";
    bool wiki = true;
    bool tgdb = true;
    // Sources (Settings > Sources): where box art and details may come from.
    bool art_libretro = true, art_ss = true, meta_libretro = true, meta_gamelist = true;
    bool detailed_log = false;  // log every button press (spark/spark.log)
    bool discord = false;  // the now-playing address for the Discord helper
    int radio_volume = 70;        // 0-100
    bool radio_in_games = false;  // keep the radio playing while a game runs
    int screensaver_min = 5;   // box art after this many minutes without a button; 0 = never
    std::string saver_style = "slideshow";  // slideshow, wall, clock or mix
    std::string saver_games = "mixed";      // mixed, recent, favorites, or a system id
    std::vector<std::string> hidden_systems;  // system ids left out of Spark
    bool art_composed = true;  // box art with a region flag and a cartridge or disc, or the plain box
    std::string console_art = "photos";   // console pictures: photos or lines (MinUIfied line art)
    std::string systems_view = "icons";  // Systems screen: icons, list, carousel, shelf, spotlight or stripes
    std::string home_layout = "classic";  // Home: "classic" or "hero"
    std::string list_view = "names";      // game lists: "names" or "covers"
    bool box_art = true;  // show box art where it's been downloaded
    bool art_guess = false;  // ...and download the closest name for games the collection doesn't have exactly
    bool web = true;      // the upload page (a web server on the network)
    bool hotkeys = true;  // in-game hotkeys, written into Main's button maps
    bool test_builds = false;
    bool large_text = false;  // Settings > Appearance > Text size
    bool wallpapers = true;   // Settings > Appearance > Wallpapers
    std::map<std::string, std::string> cores;  // Settings > Library > Cores: system id -> "_Console/SNES_20261108"
    std::string time_zone;  // a POSIX TZ string for the clock; empty = the MiSTer's own (UTC unless set up)  // Settings > Updates offers test builds instead of releases

    void load(const std::string& spark_dir);
    void save(const std::string& spark_dir) const;

private:
    std::string extra_;  // lines this version doesn't know
};

// "Start Spark when the MiSTer boots": the line Scripts/spark_autostart.sh
// manages in <root>/linux/user-startup.sh.
bool boot_start_enabled(const std::string& root);

// Saved controller layouts, in <spark_dir>/controllers.ini: one [vid:pid]
// section per controller, with "input=Button" lines.
PadMaps load_pad_maps(const std::string& spark_dir);
bool save_pad_maps(const std::string& spark_dir, const PadMaps& maps);
const char* button_name(Button b);
bool set_boot_start(const std::string& root, bool on);

}  // namespace spark
