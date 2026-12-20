// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A game's saves, as MiSTer keeps them on the SD card:
//   saves/<core>/<rom name>.sav           the game's own save (battery, memory card)
//   savestates/<core>/<rom name>_<N>.ss   save state slot N (1-4)
// <rom name> is the game file's name without its extension. Spark lists
// both folders once (and again after each game) and matches by that name,
// preferring the folder named after the game's system.
#pragma once

#include "library.h"

#include <map>
#include <string>
#include <vector>

namespace spark {

struct SaveState {
    int slot = 0;     // 1-4: F1-F4 loads it in the core
    long time = 0;    // when it was saved (unix time)
    int disc = -1;    // the disc it belongs to (multi-disc games), -1 = the game's own file
};

struct SaveInfo {
    long save_time = 0;              // the game's own save, 0 = none
    std::vector<SaveState> states;   // by slot
    bool empty() const { return !save_time && states.empty(); }
    // The most recent state, or nullptr.
    const SaveState* newest() const;
};

class SaveIndex {
public:
    explicit SaveIndex(std::string root) : root_(std::move(root)) {}
    // Lists saves/ and savestates/ again (cheap: a few folders).
    void refresh();
    SaveInfo find(const Game& g, const System& sys) const;
    // "Super Metroid (USA).sfc" -> "Super Metroid (USA)"; folders (Neo Geo sets) keep their name.
    static std::string rom_stem(const std::string& path);
    // "Super Metroid (USA)_2" -> slot 2 and "Super Metroid (USA)"; 0 if it isn't a slot name.
    static int split_slot(const std::string& stem, std::string* base);

private:
    struct Entry {
        std::string dir;  // the core folder, lower case
        long time = 0;
        int slot = 0;     // 0 = a .sav
    };
    std::string root_;
    std::multimap<std::string, Entry> files_;  // lower-case rom name -> file
};

}  // namespace spark
