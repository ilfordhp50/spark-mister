// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "oneretro.h"

#include "net.h"
#include "screenscraper.h"  // Json
#include "updates.h"        // Updater::md5_file

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

extern char** environ;

namespace spark {

namespace {

const char* kDbUrl = "https://raw.githubusercontent.com/one-retro/1retro-mister/db/db.json.zip";

long now() { return long(std::time(nullptr)); }

// Runs a program; its output goes to on_line a line at a time. Returns the exit code (-1 if it didn't start).
// Runs a program and hands back its output line by line. With quiet_secs,
// a program that says nothing for that long is stopped (returns -2).
// With out_file, the output goes to that file instead of a pipe, and is read
// once the program exits. `daemon start` leaves a watcher running that may
// still hold its output: a pipe Spark had closed would kill it on its next
// line (SIGPIPE); a file never does.
int spawn_read(const std::vector<std::string>& args, const std::function<void(const std::string&)>& on_line,
               int quiet_secs = 0, const std::string& out_file = "") {
    if (!out_file.empty()) {
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&fa, 1, out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        pid_t pid = -1;
        int sp;
        {
            std::lock_guard<std::mutex> env(env_lock());
            sp = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
        }
        posix_spawn_file_actions_destroy(&fa);
        if (sp != 0) return -1;
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        std::ifstream in(out_file);
        std::string line;
        while (std::getline(in, line))
            if (on_line) on_line(line);
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
    int fds[2];
    if (pipe(fds) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = -1;
    int sp;
    {
        std::lock_guard<std::mutex> env(env_lock());
        sp = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    }
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (sp != 0) {
        close(fds[0]);
        return -1;
    }
    std::string buf;
    char tmp[4096];
    ssize_t n;
    bool stalled = false;
    time_t heard = time(nullptr);
    for (;;) {
        if (quiet_secs > 0) {
            pollfd p{fds[0], POLLIN, 0};
            int pr = poll(&p, 1, 1000);
            if (pr == 0) {
                if (time(nullptr) - heard >= quiet_secs) {
                    stalled = true;
                    kill(pid, SIGTERM);
                    break;
                }
                continue;
            }
            if (pr < 0 && errno == EINTR) continue;
        }
        n = read(fds[0], tmp, sizeof tmp);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        heard = time(nullptr);
        buf.append(tmp, size_t(n));
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            if (on_line) on_line(buf.substr(0, nl));
            buf.erase(0, nl + 1);
        }
    }
    if (!buf.empty() && on_line) on_line(buf);
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (stalled) return -2;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int curl_get(const std::string& url, const std::string& dest) {
    std::vector<std::string> args = {"curl", "-sfL", "--connect-timeout", "10", "--max-time", "300", "-o", dest};
    add_tls_args(args, false);
    args.push_back(url);
    return spawn_read(args, nullptr);
}

// The first string under j that looks like a web address.
std::string find_url(const Json& j) {
    if (j.type == Json::String && (j.str.rfind("https://", 0) == 0 || j.str.rfind("http://", 0) == 0)) return j.str;
    for (const auto& f : j.fields)
        if (f.first != "api_url") {
            std::string u = find_url(f.second);
            if (!u.empty()) return u;
        }
    for (const auto& i : j.items) {
        std::string u = find_url(i);
        if (!u.empty()) return u;
    }
    return "";
}

bool truthy(const Json& j) { return j.type == Json::Bool && j.str == "true"; }

std::string account_name(const Json& a) {
    if (a.type == Json::String) return a.str;
    for (const char* k : {"username", "name", "display_name", "email", "id"})
        if (!a[k].text().empty()) return a[k].text();
    return a.type == Json::Object ? "your account" : "";
}

}  // namespace

namespace {

// 1Retro's own log, spark/1retro.log: every 1Retro line also goes to
// spark.log (stderr). Kept to about 256 KB, with the run before in .old.
std::string g_r1log_path;
std::mutex g_r1log_mu;
void r1log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::fputs(buf, stderr);
    if (g_r1log_path.empty()) return;
    std::lock_guard<std::mutex> l(g_r1log_mu);
    struct stat st{};
    if (stat(g_r1log_path.c_str(), &st) == 0 && st.st_size > 256 * 1024)
        std::rename(g_r1log_path.c_str(), (g_r1log_path + ".old").c_str());
    if (FILE* f = std::fopen(g_r1log_path.c_str(), "a")) {
        time_t t = time(nullptr);
        char ts[32];
        std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        const char* msg = std::strncmp(buf, "spark: ", 7) == 0 ? buf + 7 : buf;
        std::fprintf(f, "[%s] %s", ts, msg);
        std::fclose(f);
    }
}
constexpr size_t kMaxActivity = 200;
const char* const kActivityKinds[] = {"Uploaded",          "Downloaded",         "SaveStateUploaded", "SaveStateDownloaded",
                                      "ScreenshotUploaded", "DeletedLocal",       "Conflict"};
std::string tsv_clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}
}  // namespace

OneRetro::OneRetro(std::string root, std::string spark_dir) : root_(std::move(root)), spark_dir_(std::move(spark_dir)) {
    g_r1log_path = spark_dir_ + "/1retro.log";
    std::ifstream in(spark_dir_ + "/1retro-activity.tsv");
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f;
        size_t a = 0, b;
        while ((b = line.find('\t', a)) != std::string::npos) {
            f.push_back(line.substr(a, b - a));
            a = b + 1;
        }
        f.push_back(line.substr(a));
        if (f.size() < 3) continue;
        activity_.push_back({std::atol(f[0].c_str()), f[1], f[2], f.size() > 3 ? f[3] : ""});
    }
    if (activity_.size() > kMaxActivity) activity_.erase(activity_.begin(), activity_.end() - kMaxActivity);
    thread_ = std::thread([this] { worker(); });
}

OneRetro::~OneRetro() {
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = true;
        jobs_.clear();
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    if (info_.paused) run({"daemon", "start", "--root", root_});  // don't leave it stopped
}

std::string OneRetro::bin() const {
    const char* e = std::getenv("SPARK_1RETRO_BIN");
    return e && *e ? e : root_ + "/Scripts/1retro-mister";
}

std::vector<OneRetro::Activity> OneRetro::activity() const {
    std::lock_guard<std::mutex> l(mu_);
    return std::vector<Activity>(activity_.rbegin(), activity_.rend());
}

void OneRetro::record(const Activity& a) {
    std::vector<Activity> all;
    {
        std::lock_guard<std::mutex> l(mu_);
        activity_.push_back(a);
        if (activity_.size() > kMaxActivity) activity_.erase(activity_.begin());
        all = activity_;
    }
    std::string tmp = spark_dir_ + "/1retro-activity.tsv.new";
    {
        std::ofstream out(tmp);
        for (const auto& e : all)
            out << e.time << '\t' << tsv_clean(e.kind) << '\t' << tsv_clean(e.path) << '\t' << tsv_clean(e.name) << '\n';
    }
    std::rename(tmp.c_str(), (spark_dir_ + "/1retro-activity.tsv").c_str());
    ++rev_;
}

bool OneRetro::installed() const { return access(bin().c_str(), X_OK) == 0; }

OneRetro::Info OneRetro::info() const {
    std::lock_guard<std::mutex> l(mu_);
    return info_;
}

void OneRetro::set(const std::function<void(Info&)>& f) {
    {
        std::lock_guard<std::mutex> l(mu_);
        f(info_);
    }
    ++rev_;
}

void OneRetro::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> l(mu_);
        jobs_.push_back(std::move(job));
    }
    cv_.notify_all();
}

void OneRetro::worker() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [&] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        job();
    }
}

OneRetro::Result OneRetro::run(const std::vector<std::string>& args, const Line& on_line, int quiet_secs) {
    std::vector<std::string> a = {bin(), "--json", "--state-dir", root_ + "/1retro"};
    a.insert(a.end(), args.begin(), args.end());
    Result r;
    std::string last;
    int rc = spawn_read(a, [&](const std::string& line) {
        if (line.find("\"result\"") != std::string::npos) last = line;
        if (on_line) on_line(line);
    }, quiet_secs, args.size() >= 2 && args[0] == "daemon" && args[1] == "start" ? spark_dir_ + "/1retro-start.out" : "");
    std::string cmd;
    for (auto& s : args) cmd += " " + s;
    if (rc == -2) {
        r.message = "1Retro's tool stopped answering, so Spark stopped it. Try Sync now again.";
        r1log("spark: 1retro:%s: no output for %d s, stopped it\n", cmd.c_str(), quiet_secs);
        return r;
    }
    if (rc < 0) {
        r.message = "1Retro's tool didn't start";
        r1log("spark: 1retro:%s: didn't start\n", cmd.c_str());
        return r;
    }
    r.json = last;
    Json j;
    if (last.empty() || !Json::parse(last, j)) {
        r.message = "1Retro's tool gave no answer";
        r1log("spark: 1retro:%s: no answer (exit %d)\n", cmd.c_str(), rc);
        return r;
    }
    r.ok = truthy(j["ok"]);
    r.code = j["error"]["code"].text();
    r.message = j["error"]["message"].text();
    if (!r.ok) r1log("spark: 1retro:%s: %s %s\n", cmd.c_str(), r.code.c_str(), r.message.c_str());
    return r;
}

void OneRetro::refresh() { post([this] { do_refresh(); }); }

void OneRetro::pause() {
    post([this] {
        open_ = true;
        if (installed()) {
            Json dm;
            Result rd = run({"daemon", "status", "--root", root_});
            if (rd.ok) Json::parse(rd.json, dm);
            if (rd.ok && truthy(dm["data"]["running"])) {
                Result s = run({"daemon", "stop"});
                r1log("spark: 1retro: paused background sync while the 1Retro screen is open%s\n", s.ok ? "" : " (didn't stop)");
                if (s.ok) set([](Info& i) { i.paused = true; });
            }
        }
        do_refresh();
    });
}

void OneRetro::resume() {
    post([this] {
        open_ = false;
        if (info().paused) start_watcher("started background sync again");
    });
}

// Starts the watcher, or holds it until the 1Retro screen closes.
void OneRetro::start_watcher(const char* why) {
    if (open_) {
        set([](Info& i) { i.paused = true; });
        r1log("spark: 1retro: background sync starts when you leave the 1Retro screen\n");
        return;
    }
    Result d = run({"daemon", "start", "--root", root_});
    set([&](Info& i) {
        i.paused = false;
        if (d.ok) i.watching = true;
    });
    r1log("spark: 1retro: %s%s\n", why, d.ok ? "" : " (didn't start)");
}
void OneRetro::install() {
    set([](Info& i) { i.state = State::Installing; i.busy = "Installing 1Retro\xE2\x80\xA6"; i.problem.clear(); });
    post([this] { do_install(); });
}
void OneRetro::start_link() {
    set([](Info& i) { i.busy = "Getting a code\xE2\x80\xA6"; i.problem.clear(); });
    post([this] { do_link(); });
}
void OneRetro::sync_now() {
    set([](Info& i) { i.busy = "Syncing\xE2\x80\xA6"; i.problem.clear(); i.uploaded = i.downloaded = 0; });
    post([this] { do_sync(); });
}

void OneRetro::set_background(bool on) {
    set([&](Info& i) { i.busy = on ? "Turning on background sync\xE2\x80\xA6" : "Turning off background sync\xE2\x80\xA6"; });
    post([this, on] {
        Result r = run({"settings", "set", "watch_at_boot", on ? "true" : "false", "--root", root_});
        Result d;
        d.ok = true;
        if (on) start_watcher("background sync on");
        else {
            d = run({"daemon", "stop"});
            set([](Info& i) { i.paused = false; i.watching = false; });
            r1log("spark: 1retro: background sync off\n");
        }
        set([&](Info& i) {
            i.busy.clear();
            if (!r.ok || !d.ok) i.problem = !r.ok ? r.message : d.message;
        });
        do_refresh();
    });
}

void OneRetro::set_setting(const std::string& key, const std::string& value) {
    set([&](Info& i) {
        for (auto& s : i.settings)
            if (s.key == key) s.value = value;
    });
    post([this, key, value] {
        bool was = info().watching;
        if (was) run({"daemon", "stop"});
        Result r = run({"settings", "set", key, value, "--root", root_});
        if (was) run({"daemon", "start", "--root", root_});
        if (!r.ok) set([&](Info& i) { i.problem = r.message; });
        do_refresh();
    });
}

void OneRetro::sign_out() {
    set([](Info& i) { i.busy = "Signing out\xE2\x80\xA6"; });
    post([this] {
        run({"daemon", "stop"});
        set([](Info& i) { i.paused = false; i.watching = false; });
        run({"settings", "set", "watch_at_boot", "false", "--root", root_});
        Result r = run({"logout"});
        set([&](Info& i) {
            i.busy.clear();
            if (!r.ok) i.problem = r.message;
        });
        do_refresh();
    });
}

void OneRetro::tick() {
    long t = now();
    bool go = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (info_.state == State::Linking && !info_.code.empty() && !polling_ && jobs_.empty() && t >= next_poll_ &&
            (info_.code_expires == 0 || t < info_.code_expires)) {
            polling_ = true;
            next_poll_ = t + poll_every_;
            go = true;
        }
    }
    if (go) post([this] { do_poll(); });
}

void OneRetro::do_refresh() {
    if (!installed()) {
        set([](Info& i) { if (i.state != State::Installing) i.state = State::NotInstalled; });
        return;
    }
    Json st, dm, sl;
    Result rd = run({"daemon", "status", "--root", root_});
    if (rd.ok) Json::parse(rd.json, dm);
    if (rd.ok && truthy(dm["data"]["running"])) {
        // The watcher only runs when signed in, and while it runs 1Retro
        // answers nothing else; keep what Spark already knows.
        set([&](Info& i) {
            i.watching = true;
            i.at_boot = truthy(dm["data"]["at_boot"]);
            if (i.state != State::Linking && i.state != State::Installing) i.state = State::Linked;
        });
        std::string state = "signed in, background sync running";
        if (state != last_state_) {
            r1log("spark: 1retro: %s\n", state.c_str());
            last_state_ = state;
        }
        return;
    }
    Result rs = run({"status"});
    if (rs.ok) Json::parse(rs.json, st);
    Result rl = run({"settings", "list", "--root", root_});
    if (rl.ok) Json::parse(rl.json, sl);
    set([&](Info& i) {
        if (rd.ok) {
            i.watching = truthy(dm["data"]["running"]);
            i.at_boot = truthy(dm["data"]["at_boot"]);
        }
        if (rs.ok) {
            const Json& d = st["data"];
            bool in = truthy(d["signed_in"]);
            if (in) i.state = State::Linked;
            else if (i.state != State::Linking) i.state = State::NotLinked;
            i.account = in ? account_name(d["account"]) : "";
            i.last_sync = std::atol(d["last_sync_at"].text().c_str());
            i.saves = std::atoi(d["saves_tracked"].text().c_str());
            i.version = d["version"].text();
        } else if (i.state == State::Unknown || i.state == State::NotInstalled || i.state == State::Installing) {
            i.state = State::Problem;
            i.problem = rs.message;
        }
        if (rl.ok) {
            i.settings.clear();
            for (const Json& s : sl["data"]["settings"].items) {
                Setting x;
                x.key = s["key"].text();
                x.label = s["label"].text();
                x.type = s["type"].text();
                x.value = s["value"].text();
                for (const Json& c : s["choices"].items) x.choices.push_back({c["value"].text(), c["label"].text()});
                i.settings.push_back(x);
            }
        }
    });
    // Say how things stand whenever that changes, so the 1Retro log tells
    // the story without every refresh.
    Info now_info = info();
    std::string state = std::string(now_info.state == State::Linked ? "signed in" : "not signed in") +
                        ", " + std::to_string(now_info.saves) + " saves, background sync " +
                        (now_info.watching ? "running" : "not running") + ", at boot " + (now_info.at_boot ? "on" : "off") +
                        (now_info.version.empty() ? "" : ", tool " + now_info.version);
    if (state != last_state_) {
        r1log("spark: 1retro: %s\n", state.c_str());
        last_state_ = state;
    }
}

void OneRetro::do_install() {
    const char* e = std::getenv("SPARK_1RETRO_DB");
    std::string db_url = e && *e ? e : kDbUrl;
    std::string zip = spark_dir_ + "/1retro-db.zip";
    int rc = curl_get(db_url, zip);
    std::string body;
    if (rc == 0) spawn_read({"unzip", "-p", zip}, [&](const std::string& l) { body += l + "\n"; });
    std::remove(zip.c_str());
    Json db;
    auto fail = [&](const std::string& why) {
        r1log("spark: 1retro: install failed: %s\n", why.c_str());
        set([&](Info& i) { i.state = State::NotInstalled; i.busy.clear(); i.problem = why; });
    };
    if (rc != 0) return fail("Couldn't reach GitHub to download 1Retro (curl " + std::to_string(rc) + ").");
    if (!Json::parse(body, db) || db["files"].fields.empty()) return fail("1Retro's download list didn't make sense.");
    std::vector<std::pair<std::string, std::string>> ready;
    for (const auto& f : db["files"].fields) {
        const std::string& rel = f.first;
        if (rel != "Scripts/1retro-mister" && rel != "Scripts/1retro.sh") continue;  // only what we know
        std::string dest = root_ + "/" + rel, part = dest + ".new";
        mkdir((root_ + "/Scripts").c_str(), 0755);
        if (curl_get(f.second["url"].text(), part) != 0 || Updater::md5_file(part) != f.second["hash"].text()) {
            std::remove(part.c_str());
            for (auto& r : ready) std::remove(r.first.c_str());
            return fail("A 1Retro file didn't download properly. Try again.");
        }
        chmod(part.c_str(), 0755);
        ready.emplace_back(part, dest);
    }
    if (ready.empty()) return fail("1Retro's download list had nothing for the MiSTer.");
    for (auto& r : ready) std::rename(r.first.c_str(), r.second.c_str());
    // So update_all keeps 1Retro up to date from now on, the way 1Retro's own instructions set it up.
    std::string ini = root_ + "/downloader_1retro.ini";
    if (access(ini.c_str(), F_OK) != 0) {
        std::string base = db_url.substr(0, db_url.rfind('/') + 1);
        if (curl_get(base + "downloader_1retro.ini", ini + ".new") == 0) std::rename((ini + ".new").c_str(), ini.c_str());
        else std::remove((ini + ".new").c_str());
    }
    sync();
    r1log("spark: 1retro: installed\n");
    set([](Info& i) { i.state = State::NotLinked; i.busy.clear(); });
    do_refresh();
    if (info().state == State::NotLinked) do_link();
}

void OneRetro::do_link() {
    Result r = run({"login", "--start"});
    Json j;
    Json::parse(r.json, j);
    const Json& d = j["data"];
    if (!r.ok) {
        set([&](Info& i) { i.busy.clear(); i.problem = r.message.empty() ? "Couldn't get a code." : r.message; });
        return;
    }
    if (truthy(d["signed_in"]) || truthy(d["linked"])) {  // already linked
        set([](Info& i) { i.busy.clear(); });
        return do_refresh();
    }
    // The big letters are only the short code you type. The device ID
    // (device_code, 8 characters) belongs in the link, never on screen.
    std::string code;
    for (const char* k : {"user_code", "code"})
        if (code.empty()) code = d[k].text();
    std::string device = d["device_code"].text();
    if (!device.empty() && code == device) code.clear();
    long expires = std::atol(d["expires_at"].text().c_str());
    if (!expires && !d["expires_in_seconds"].text().empty()) expires = now() + std::atol(d["expires_in_seconds"].text().c_str());
    if (!expires) expires = now() + 15 * 60;
    int every = std::atoi(d["poll_interval_seconds"].text().c_str());
    // The secret token in the answer is never read, shown or logged: only
    // the public device ID (in the link) and the short code are.
    std::string url = find_url(d);
    if (url.empty() && !device.empty()) url = "https://device.1retro.com/" + device;
    r1log("spark: 1retro: link code %s at %s (device %s)\n", code.c_str(), url.c_str(),
                 device.empty() ? "-" : device.c_str());
    {
        std::lock_guard<std::mutex> l(mu_);
        poll_every_ = every > 0 ? std::max(2, every) : 4;
        next_poll_ = now() + poll_every_;
        info_.state = State::Linking;
        info_.code = code;
        info_.link_url = url;
        info_.code_expires = expires;
        info_.busy.clear();
        info_.problem = code.empty() ? "1Retro didn't give a code." : "";
    }
    ++rev_;
}

void OneRetro::do_poll() {
    Result r = run({"login", "--poll"});
    Json j;
    Json::parse(r.json, j);
    const Json& d = j["data"];
    bool linked = r.ok && (truthy(d["linked"]) || truthy(d["signed_in"]) || d["phase"].text() == "linked" ||
                           (d["account"].type != Json::Null && !account_name(d["account"]).empty()));
    {
        std::lock_guard<std::mutex> l(mu_);
        polling_ = false;
    }
    if (linked) {
        r1log("spark: 1retro: linked\n");
        set([](Info& i) { i.state = State::Linked; i.code.clear(); i.link_url.clear(); });
        do_refresh();
        // Sync right away, then keep syncing in the background (and from every boot).
        set([](Info& i) { i.busy = "Syncing\xE2\x80\xA6"; i.uploaded = i.downloaded = 0; });
        do_sync();
        Result b = run({"settings", "set", "watch_at_boot", "true", "--root", root_});
        if (!b.ok) r1log("spark: 1retro: couldn't turn on background sync at boot\n");
        start_watcher("background sync on");
        do_refresh();
    } else if (!r.ok && (r.code == "expired" || r.code == "code_expired")) {
        set([](Info& i) { i.code_expires = now(); });
    }
}

void OneRetro::do_sync() {
    bool was = info().watching;
    if (was) run({"daemon", "stop"});
    int up = 0, down = 0, lines = 0;
    std::string events;  // the kinds of progress line 1Retro sends, for the log
    std::string last_what;
    int logged = 0;
    Result r = run({"sync", "--root", root_}, [&](const std::string& line) {
        ++lines;
        Json lj;
        Json::parse(line, lj);
        std::string ev = lj["event"].text();
        if (!ev.empty() && ev != "result" && events.find(" " + ev + " ") == std::string::npos && events.size() < 200)
            events += " " + ev + " ";
        // Remember each save, state or screenshot it moved.
        std::string kind = lj["kind"].text();
        for (const char* k : kActivityKinds)
            if (kind == k) {
                std::string path = lj["save_path"].text();
                if (path.empty()) path = lj["path"].text();
                if (!path.empty()) record({long(time(nullptr)), kind, path, lj["game_name"].text()});
            }
        // What 1Retro says it's doing, such as "Hashing local ROMs", with a
        // count when it gives one. The first sync reads every game file.
        if (ev != "result") {
            std::string what;
            for (const char* k : {"message", "phase", "step", "label", "title", "text"})
                if (what.empty() && lj[k].type == Json::String) what = lj[k].text();
            std::string pos, len;
            for (const char* k : {"pos", "done", "current", "count"})
                if (pos.empty()) pos = lj[k].text();
            for (const char* k : {"len", "total", "of"})
                if (len.empty()) len = lj[k].text();
            if (what.size() > 60) what = what.substr(0, 57) + "...";
            if (!what.empty() && what != last_what && logged < 40) {
                r1log("spark: 1retro: sync: %s\n", what.c_str());
                ++logged;
            }
            if (!what.empty()) last_what = what;
            if (!last_what.empty() && !(up || down)) {
                std::string b = "Syncing\xE2\x80\xA6 " + last_what;
                if (!pos.empty() && !len.empty() && len != "0") b += " (" + pos + " of " + len + ")";
                set([&](Info& i) { i.busy = b; });
            }
        }
        bool u = line.find("\"Uploaded\"") != std::string::npos || line.find("\"uploaded\"") != std::string::npos;
        bool dn = line.find("\"Downloaded\"") != std::string::npos || line.find("\"downloaded\"") != std::string::npos;
        if (!u && !dn) return;
        up += u;
        down += dn;
        set([&](Info& i) {
            i.uploaded = up;
            i.downloaded = down;
            i.busy = "Syncing\xE2\x80\xA6 " + std::to_string(up) + " up, " + std::to_string(down) + " down";
        });
    }, 15 * 60);  // the first sync can take hours, but never 15 minutes of silence
    if (was) run({"daemon", "start", "--root", root_});
    r1log("spark: 1retro: sync %s: %d up, %d down (%d lines;%s)\n", r.ok ? "done" : "failed", up, down, lines,
                 events.empty() ? " no progress lines" : events.c_str());
    set([&](Info& i) {
        i.busy.clear();
        i.last_result = now();
        if (!r.ok) i.problem = r.message.empty() ? "The sync didn't finish." : r.message;
        else if (!up && !down) i.last_summary = "Everything was already in sync";
        else i.last_summary = std::to_string(up) + (up == 1 ? " save" : " saves") + " up, " + std::to_string(down) + " down";
    });
    do_refresh();
}

}  // namespace spark
