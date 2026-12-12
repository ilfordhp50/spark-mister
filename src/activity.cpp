#include "activity.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace spark {

namespace {

constexpr const char* kHistory = "activity.tsv";
constexpr const char* kOpen = "activity.open";
constexpr int kSaveEvery = 120;  // seconds

std::string clean(const std::string& s) {
    std::string o;
    for (char c : s) o += (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    return o;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out;
    size_t p = 0;
    while (true) {
        size_t t = line.find('\t', p);
        out.push_back(line.substr(p, t == std::string::npos ? std::string::npos : t - p));
        if (t == std::string::npos) break;
        p = t + 1;
    }
    return out;
}

std::string line_for(const Session& s) {
    return std::to_string(s.start) + "\t" + std::to_string(s.seconds) + "\t" + clean(s.system) + "\t" +
           clean(s.path) + "\t" + clean(s.title) + "\n";
}

}  // namespace

void Activity::load(const std::string& spark_dir, const std::string& root) {
    dir_ = spark_dir;
    root_ = root;
    if (const char* m = std::getenv("SPARK_MIN_SESSION")) min_seconds_ = std::atoi(m);
    sessions_.clear();
    per_game_.clear();
    total_ = 0;
    std::ifstream in(dir_ + "/" + kHistory);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto f = split_tabs(line);
        if (f.size() < 5) continue;
        Session s{std::atoll(f[0].c_str()), std::atoi(f[1].c_str()), f[2], f[3], f[4]};
        if (s.seconds > 0) add(s, false);
    }
    // A session the MiSTer was switched off in.
    std::ifstream open(dir_ + "/" + kOpen);
    if (std::getline(open, line)) {
        auto f = split_tabs(line);
        if (f.size() >= 5) {
            Session s{std::atoll(f[0].c_str()), std::atoi(f[1].c_str()), f[2], f[3], f[4]};
            if (s.seconds >= min_seconds_) {
                std::fprintf(stderr, "spark: activity: finished a session left open (%s, %d s)\n", s.title.c_str(),
                             s.seconds);
                add(s, true);
            }
        }
    }
    open.close();
    std::remove((dir_ + "/" + kOpen).c_str());
}

std::string Activity::rel(const std::string& abs_path) const {
    if (!root_.empty() && abs_path.rfind(root_ + "/", 0) == 0) return abs_path.substr(root_.size() + 1);
    return abs_path;
}

void Activity::add(const Session& s, bool write) {
    sessions_.push_back(s);
    total_ += s.seconds;
    if (!s.path.empty()) {
        per_game_[s.path] += s.seconds;
        if (known_date(s.start)) last_game_[s.path] = std::max(last_game_[s.path], s.start + s.seconds);
    }
    ++revision_;
    if (!write) return;
    bool fresh = !std::ifstream(dir_ + "/" + kHistory).good();
    std::ofstream out(dir_ + "/" + kHistory, std::ios::app);
    if (fresh) out << "# Spark play history: start (Unix time)\tseconds\tsystem\tgame path\ttitle\n";
    out << line_for(s);
}

void Activity::begin(const std::string& system, const std::string& abs_path, const std::string& title) {
    if (active_) end();
    active_ = true;
    current_ = Session{(long long)std::time(nullptr), 0, system, abs_path.empty() ? "" : rel(abs_path), title};
    began_ = saved_ = std::chrono::steady_clock::now();
    std::fprintf(stderr, "spark: activity: playing %s (%s)\n", title.c_str(), system.c_str());
    write_open();
}

void Activity::write_open() const {
    Session s = current_;
    s.seconds = int(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began_).count());
    s.start = (long long)std::time(nullptr) - s.seconds;
    std::ofstream(dir_ + "/" + kOpen, std::ios::trunc) << line_for(s);
}

void Activity::tick() {
    if (!active_) return;
    auto now = std::chrono::steady_clock::now();
    if (now - saved_ < std::chrono::seconds(kSaveEvery)) return;
    saved_ = now;
    write_open();
}

void Activity::end() {
    if (!active_) return;
    active_ = false;
    Session s = current_;
    s.seconds = int(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began_).count());
    s.start = (long long)std::time(nullptr) - s.seconds;
    std::remove((dir_ + "/" + kOpen).c_str());
    if (s.seconds < min_seconds_) return;  // a core that didn't really start, or a quick look
    std::fprintf(stderr, "spark: activity: played %s for %d s\n", s.title.c_str(), s.seconds);
    add(s, true);
}

long long Activity::seconds_for(const std::string& abs_path) const {
    auto it = per_game_.find(rel(abs_path));
    return it == per_game_.end() ? 0 : it->second;
}

long long Activity::last_for(const std::string& abs_path) const {
    auto it = last_game_.find(rel(abs_path));
    return it == last_game_.end() ? 0 : it->second;
}

std::string Activity::when(long long t, long long now) {
    if (!known_date(t) || !known_date(now)) return "";
    time_t a = time_t(t), b = time_t(now);
    struct tm ta {}, tb {};
    localtime_r(&a, &ta);
    localtime_r(&b, &tb);
    // Whole days between the two dates (noon to noon dodges clock changes).
    ta.tm_hour = tb.tm_hour = 12;
    ta.tm_min = tb.tm_min = ta.tm_sec = tb.tm_sec = 0;
    long long days = (long long)(std::difftime(mktime(&tb), mktime(&ta)) / 86400.0 + 0.5);
    if (days <= 0) return "Today";
    if (days == 1) return "Yesterday";
    static const char* wd[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* mo[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (days < 7) return wd[ta.tm_wday];
    std::string s = std::string(mo[ta.tm_mon]) + " " + std::to_string(ta.tm_mday);
    if (ta.tm_year != tb.tm_year) s += ", " + std::to_string(1900 + ta.tm_year);
    return s;
}

std::string Activity::duration(long long s) {
    if (s < 60) return "under a minute";
    if (s < 3600) return std::to_string(s / 60) + " min";
    if (s < 36000) {
        long long h = s / 3600, m = (s % 3600) / 60;
        return std::to_string(h) + " h" + (m ? " " + std::to_string(m) + " min" : "");
    }
    return std::to_string((s + 1800) / 3600) + " h";
}

}  // namespace spark
