// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// In-game hotkeys. While a game runs, Main reads the controllers on its own
// (it grabs them), so Spark can't watch for button combos. Main does have
// "advanced" button maps, per core and per controller: a combo of up to four
// inputs that presses keyboard keys. Spark writes its hotkeys into those
// files (config/inputs/<CORE>_advanced_input_<vid>_<pid>_v1.map), and the
// cores' save state code takes the keys: Alt+F1 saves to slot 1, F1 loads.
// Entries the player made in Main's own Advanced menu are kept.
#pragma once

#include "platform.h"

#include <array>
#include <string>
#include <vector>

namespace spark {

enum class HotAction { Save1, Load1, Save2, Load2, Menu, Count };
constexpr int kHotActions = int(HotAction::Count);

const char* hot_action_name(HotAction a);   // "Save state, slot 1"
const char* hot_action_key(HotAction a);    // "save1" (hotkeys.ini)

// A combo: the buttons held together (2 to 4), in Spark's names.
using Combo = std::vector<Button>;
std::string combo_text(const Combo& c);     // "Select + R1"

struct Hotkeys {
    std::array<Combo, kHotActions> combos;

    Hotkeys();                               // the defaults
    static Combo default_combo(HotAction a);
    void load(const std::string& spark_dir); // spark/hotkeys.ini
    bool save(const std::string& spark_dir) const;
    // Another action already using exactly these buttons, or Count.
    HotAction clash(HotAction a, const Combo& c) const;
};

// The raw input a controller sends for a Spark button: from its saved
// layout, else the usual Linux gamepad codes. 0 when unknown.
int raw_code_for(Button b, const PadMap* layout);
// And back: which Spark button a raw input is on this controller.
Button button_for_raw(int code, const PadMap* layout);

// Write (on) or remove (off) Spark's hotkeys in Main's advanced maps for these
// controllers ("vid:pid"), plus any controller Main already has files for.
// Only files whose contents change are written. Returns files changed.
int sync_mister_hotkeys(const std::string& root, bool on, const Hotkeys& hk, const std::vector<std::string>& pads,
                        const PadMaps& layouts);

}  // namespace spark
