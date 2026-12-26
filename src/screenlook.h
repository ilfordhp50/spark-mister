// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>
#include <string>
#include <vector>

namespace spark {

// Filterss: MiSTer's video filters, shadow masks and gamma, chosen per
// core. Spark writes a preset_default line into the core's section of
// MiSTer.ini (a preset file is a filter, mask and gamma together), and moves
// the core's own saved video settings (config/<core>_scaler.cfg and friends)
// into spark/backup/video, because those would win over the preset.
struct Look {
    std::string name;    // "CRT TV", or a preset's file name
    std::string about;   // one line for the picker
    std::string preset;  // relative to presets/, "" = MiSTer's own setting
    std::string kind;    // preview: sharp, smooth, scanlines, crt, arcade, lcd, own
    bool builtin = false;
    bool installed = true;  // the filter, mask and gamma files it needs are on the card
};

class ScreenLooks {
public:
    ScreenLooks(std::string root, std::string spark_dir);
    void load();  // the presets folder, MiSTer.ini and the core names Spark has seen
    const std::vector<Look>& looks() const { return looks_; }
    // The MiSTer.ini section for a system's core: the name MiSTer reported the
    // last time it ran, else the core file's name ("_Console/SNES" -> "SNES").
    std::string section(const std::string& system_id, const std::string& rbf) const;
    int current(const std::string& section) const;  // index into looks(); last = MiSTer's own
    // Use a look for these sections. False with a reason if MiSTer.ini couldn't be written.
    bool apply(const std::vector<std::string>& sections, int look, std::string& error);
    // A core started for a system: remember the name MiSTer gave it.
    void learn(const std::string& system_id, const std::string& core);

private:
    std::string root_, spark_dir_;
    std::vector<Look> looks_;
    std::map<std::string, std::string> names_;    // system id -> core name
    std::map<std::string, std::string> chosen_;   // lower-case section -> preset_default
    void read_ini();
    bool write_builtin(const Look& l) const;
    void move_saved(const std::string& section, bool restore) const;
};

}  // namespace spark
