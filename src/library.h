// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <map>
#include <string>
#include <vector>

namespace spark {

// How Main should load one kind of file. These map to the <file> element of
// an MGL: type "f" = file slot, "s" = CD/disk image slot; index = which of the
// core's file slots; delay = seconds Main waits before loading.
struct LoadRule {
    std::vector<std::string> extensions;  // lower case, with the dot
    char type = 'f';
    int index = 0;
    int delay = 1;
};

struct System {
    std::string id;          // stable id, used in recent.txt
    std::string name;        // shown to the player
    std::string short_name;  // shown on cards, a few letters
    std::vector<std::string> folders;  // under games/, matched ignoring case
    std::string rbf;         // core path relative to the SD root, no date/extension
    std::string setname;     // optional MGL <setname>
    std::vector<LoadRule> rules;
    bool arcade = false;     // .mra files from _Arcade, loaded directly
    unsigned color = 0;      // accent color for the system's cards (0xRRGGBB)
};

struct Game {
    std::string title;   // cleaned for display: "Super Metroid"
    std::string tags;    // "(USA) (Rev 1)"
    std::string path;    // absolute path; may point inside a .zip
    std::string ext;     // lower case, with the dot
    int system = -1;     // index into Library::systems()
    // A game on more than one disc: every disc's path, disc 1 first. `path` is
    // disc 1 (box art, favorites and play time go by it). Empty for one disc.
    std::vector<std::string> discs;
};

// A core file on the SD card.
struct CoreFile {
    std::string rel;     // "_Console/SNES_20261108": what an .mgl names (no .rbf)
    std::string file;    // "SNES_20261108.rbf"
    std::string folder;  // "_Console"
    std::string base;    // "SNES"
    std::string date;    // "2026-11-08", or "" if the name has none
};

// What Spark knows about a core, for Apps > Cores.
struct CoreInfo {
    const char* base;        // file name before the date, any case
    const char* name;        // "Commodore 64"
    const char* maker_year;  // "Commodore · 1982"
    char kind;               // 'c' computer, 'k' console, 'h' handheld, 'o' other
    const char* system;      // a Spark system id with a console picture, or ""
};
const CoreInfo* core_info(const std::string& base);

// "(USA) (Disc 2)" -> 2, and the tags without it ("(USA)"); 0 if no disc number.
int disc_number(const std::string& tags, std::string* rest = nullptr);

class Library {
public:
    explicit Library(std::string root);

    static const std::vector<System>& systems();

    // Walks games/ (and _Arcade/) and fills games(). Safe to run on a worker
    // thread; progress() and scanning() can be read from the UI meanwhile.
    void scan();
    // Call before starting scan() on another thread, so scanning() is true at once.
    void scan_started() { scanning_ = true; found_ = 0; }
    bool scanning() const { return scanning_; }
    // A finished scan() is held back until apply_scan() (UI thread) takes it,
    // so lists on screen never change under the player. Returns true if
    // games() changed.
    bool apply_scan();

    // The game list from the last scan, kept in <spark_dir>/games.cache so
    // Spark can show its home screen at once after power-on.
    bool load_cache(const std::string& spark_dir);
    void save_cache(const std::string& spark_dir) const;
    int progress() const { return found_; }

    const std::vector<Game>& games() const { return games_; }
    // Indexes into games() for one system, sorted by title. Hidden systems
    // (Settings > Library > Hide systems) are left out of these, of
    // recent() and of favorites(); games() itself keeps every game.
    std::vector<int> games_for(int system) const;
    int count_for(int system) const;
    std::vector<int> all_sorted(bool with_hidden = false) const;
    int count_all(int system) const;  // hidden or not
    int visible_count() const;
    void set_hidden(const std::vector<std::string>& system_ids);
    bool hidden(int system) const { return system >= 0 && system < int(hidden_.size()) && hidden_[system]; }

    // Builds the file Main will load: an .mgl in temp_dir, or the .mra itself.
    // Returns an empty string and sets error if the core is missing.
    std::string prepare_launch(const Game& g, const std::string& temp_dir,
                               std::string& error) const;

    // Cores. cores_for: every core on the card that can run the system, newest
    // first (from its own folder, _Unstable and _Alternative). all_cores: the
    // newest of each core in _Computer, _Console, _Other and _Utility.
    std::vector<CoreFile> cores_for(int system) const;
    std::vector<CoreFile> all_cores() const;
    // Settings > Library > Cores: system id -> core rel path. A choice whose
    // file is gone is ignored, and the newest core is used.
    void set_core_choices(const std::map<std::string, std::string>& c) { core_choice_ = c; }
    std::string chosen_core(int system) const;  // "" when automatic or gone
    std::string core_in_use(int system) const;  // chosen, else newest; "" if none
    std::string newest_core(int system) const;  // what "automatic" uses; "" if none
    // An .mgl that starts a core with nothing loaded.
    std::string prepare_core(const CoreFile& c, const std::string& temp_dir, std::string& error) const;

    // Recently played, most recent first. Stored in <spark_dir>/recent.txt.
    void load_recent(const std::string& spark_dir);
    void add_recent(const Game& g, const std::string& spark_dir);
    std::vector<int> recent() const;  // indexes into games()

    // Favorites, kept in <spark_dir>/favorites.txt (system id, path).
    void load_favorites(const std::string& spark_dir);
    bool is_favorite(const Game& g) const;
    // Adds or removes g; returns true if it is now a favorite.
    bool toggle_favorite(const Game& g, const std::string& spark_dir);
    std::vector<int> favorites() const;  // indexes into games(), by title
    int favorite_count() const { return int(favorites().size()); }

    const std::string& root() const { return root_; }

private:
    std::string find_core(const System& s) const;
    std::string games_dir() const { return root_ + "/games"; }

    std::string root_;
    std::map<std::string, std::string> core_choice_;
    std::vector<Game> games_;
    std::vector<bool> hidden_;  // by system index
    std::vector<Game> pending_;          // written by scan(), taken by apply_scan()
    std::atomic<bool> has_pending_{false};
    std::vector<std::pair<std::string, std::string>> recent_;  // system id, path
    std::vector<std::pair<std::string, std::string>> favorites_;  // system id, path
    std::atomic<bool> scanning_{false};
    std::atomic<int> found_{0};
};

// "Super Metroid (Japan, USA) (En,Ja).sfc" -> title "Super Metroid",
// tags "(Japan, USA) (En,Ja)". Exposed for tests.
void split_title(const std::string& filename_no_ext, std::string& title, std::string& tags);

// What MiSTer's Neo Geo loader will find for a romset (a .zip or a folder),
// checked the way it checks: the set's file list in romset.xml or
// romsets.xml, then each file. A set it can't find files for loads as a black
// screen, so Spark says what's wrong instead.
struct NeoCheck {
    bool romset = false;       // a zip or folder set (not .neo, not a Darksoft folder)
    std::string set;           // e.g. "mslug"
    std::string xml;           // the file list Main will read
    bool xml_found = false;
    bool in_xml = false;       // the set has an entry
    int listed = 0;            // files the entry lists
    std::vector<std::string> missing;
    std::string bios;          // which system BIOS the core will load
};
NeoCheck neogeo_check(const std::string& game_path, const std::string& neogeo_dir);

}  // namespace spark
