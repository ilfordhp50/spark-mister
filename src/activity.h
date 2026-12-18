// Play history: one line per session in spark/activity.tsv on the SD card.
//
// A session starts when a core is running a game and ends when MiSTer is back
// in its menu. While it runs, spark/activity.open holds it (rewritten every
// couple of minutes), so switching the MiSTer off mid-game still counts: the
// next start of Spark finishes it from there.
//
// Durations come from the monotonic clock. The MiSTer has no clock battery and
// may only learn the date from the network some time after boot, so a
// session's start is taken as (wall clock at the end - duration); starts
// before 2020 mean "date unknown" and only count towards totals.
#pragma once

#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace spark {

struct Session {
    long long start = 0;  // Unix time, local clock
    int seconds = 0;
    std::string system;   // System::id, or "core:NAME" for a core Spark doesn't know
    std::string path;     // game path relative to the SD root ("" if unknown)
    std::string title;    // shown to the player
};

class Activity {
public:
    // Reads the history; finishes a session left open by a power cut.
    void load(const std::string& spark_dir, const std::string& root);

    void begin(const std::string& system, const std::string& abs_path, const std::string& title);
    void tick();  // call while a game runs: saves progress now and then
    void end();
    bool active() const { return active_; }

    const std::vector<Session>& sessions() const { return sessions_; }
    // Total seconds played, for one game (absolute path) or everything.
    long long seconds_for(const std::string& abs_path) const;
    // When a game was last played (Unix time it ended), 0 if never or the date wasn't known.
    long long last_for(const std::string& abs_path) const;
    // "Today", "Yesterday", "Tuesday", "Dec 2"; "" for an unknown date.
    static std::string when(long long t, long long now);
    long long total_seconds() const { return total_; }
    // Changes every time a session is added (for caches built on sessions()).
    int revision() const { return revision_; }

    // "12 h", "45 min", "under a minute"
    static std::string duration(long long seconds);
    static bool known_date(long long t) { return t >= 1577836800; }  // 2020-01-01
    // A game's path as sessions store it: relative to the SD card.
    std::string rel(const std::string& abs_path) const;

private:
    void add(const Session& s, bool write);
    void write_open() const;

    std::string dir_, root_;
    std::vector<Session> sessions_;
    std::map<std::string, long long> per_game_;
    std::map<std::string, long long> last_game_;  // path -> when it last ended
    long long total_ = 0;
    int revision_ = 0;
    int min_seconds_ = 10;

    bool active_ = false;
    Session current_;
    std::chrono::steady_clock::time_point began_, saved_;
};

}  // namespace spark
