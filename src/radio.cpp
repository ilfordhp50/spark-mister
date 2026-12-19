// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "radio.h"
#include "net.h"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>

extern char** environ;

namespace spark {

#ifndef SPARK_VERSION
#define SPARK_VERSION "dev"
#endif

const std::vector<Station>& Radio::builtin() {
    // MP3 streams only: mpg123 plays nothing else.
    static const std::vector<Station> list = {
        {"Rainwave \xC2\xB7 Video Game", "https://relay.rainwave.cc/game.mp3", "Game soundtracks"},
        {"Rainwave \xC2\xB7 OC ReMix", "https://relay.rainwave.cc/ocremix.mp3", "Fan remixes of game music"},
        {"Rainwave \xC2\xB7 Covers", "https://relay.rainwave.cc/covers.mp3", "Bands covering game music"},
        {"Rainwave \xC2\xB7 Chiptune", "https://relay.rainwave.cc/chiptune.mp3", "8-bit and demoscene"},
        {"Groove Salad", "https://ice1.somafm.com/groovesalad-128-mp3", "SomaFM \xC2\xB7 Ambient"},
        {"DEF CON Radio", "https://ice1.somafm.com/defcon-128-mp3", "SomaFM \xC2\xB7 Electronic"},
        {"Secret Agent", "https://ice1.somafm.com/secretagent-128-mp3", "SomaFM \xC2\xB7 Lounge"},
        {"Space Station Soma", "https://ice1.somafm.com/spacestation-128-mp3", "SomaFM \xC2\xB7 Space"},
    };
    return list;
}

std::vector<Station> Radio::load_own(const std::string& spark_dir) {
    std::vector<Station> out;
    std::ifstream f(spark_dir + "/radio.tsv");
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        Station s;
        size_t a = line.find('\t');
        if (a == std::string::npos) continue;
        s.name = line.substr(0, a);
        size_t b = line.find('\t', a + 1);
        s.url = line.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
        if (b != std::string::npos) s.about = line.substr(b + 1);
        s.own = true;
        if (!s.name.empty() && (s.url.rfind("http://", 0) == 0 || s.url.rfind("https://", 0) == 0)) out.push_back(s);
    }
    return out;
}

bool Radio::save_own(const std::string& spark_dir, const std::vector<Station>& own) {
    std::string path = spark_dir + "/radio.tsv", tmp = path + ".tmp";
    {
        std::ofstream f(tmp);
        if (!f) return false;
        f << "# Your radio stations: name, address, description (tab between). Edit on the upload page.\n";
        for (const Station& s : own) f << s.name << '\t' << s.url << '\t' << s.about << '\n';
        if (!f) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

Radio::Radio(std::string spark_dir) : dir_(std::move(spark_dir)) {
    signal(SIGPIPE, SIG_IGN);  // a player that quits must not take Spark with it
    reload();
}

Radio::~Radio() { stop(); }

void Radio::reload() {
    favorites_.clear();
    std::ifstream f(dir_ + "/radio-favorites.txt");
    std::string line;
    while (std::getline(f, line))
        if (!line.empty()) favorites_.push_back(line);
    stations_.clear();
    std::vector<Station> all = builtin();
    for (const Station& s : load_own(dir_)) all.push_back(s);
    for (const Station& s : all)  // favorites first, in their own order
        if (favorite(s.url)) stations_.push_back(s);
    for (const Station& s : all)
        if (!favorite(s.url)) stations_.push_back(s);
}

bool Radio::favorite(const std::string& url) const {
    return std::find(favorites_.begin(), favorites_.end(), url) != favorites_.end();
}

void Radio::toggle_favorite(const std::string& url) {
    auto it = std::find(favorites_.begin(), favorites_.end(), url);
    if (it != favorites_.end()) favorites_.erase(it);
    else favorites_.push_back(url);
    std::ofstream f(dir_ + "/radio-favorites.txt");
    for (const std::string& u : favorites_) f << u << '\n';
    reload();
}

std::string Radio::playing_url() const {
    std::lock_guard<std::mutex> l(mu_);
    return state_ == State::Off ? "" : url_;
}
std::string Radio::playing_name() const {
    std::lock_guard<std::mutex> l(mu_);
    return name_;
}
std::string Radio::title() const {
    std::lock_guard<std::mutex> l(mu_);
    return title_;
}
std::string Radio::error() const {
    std::lock_guard<std::mutex> l(mu_);
    return error_;
}

void Radio::set_state(State s, const std::string& err) {
    {
        std::lock_guard<std::mutex> l(mu_);
        if (s == State::Error) error_ = err;
        if (s != State::Playing) title_.clear();
    }
    state_ = s;
    changed_ = true;
}

void Radio::kill_children() {
    if (int p = curl_pid_) kill(p, SIGTERM);
    if (int p = player_pid_) kill(p, SIGTERM);
}

void Radio::play(const Station& s) {
    stop();
    {
        std::lock_guard<std::mutex> l(mu_);
        url_ = s.url;
        name_ = s.name;
        title_.clear();
        error_.clear();
    }
    state_ = State::Connecting;
    changed_ = true;
    since_ = (long long)std::time(nullptr);
    unsigned gen = ++gen_;
    std::fprintf(stderr, "spark: radio: playing %s\n", s.name.c_str());
    thread_ = std::thread(&Radio::run, this, s, gen);
}

void Radio::stop() {
    ++gen_;
    kill_children();
    if (thread_.joinable()) thread_.join();
    if (state_ != State::Off) {
        state_ = State::Off;
        changed_ = true;
    }
}

void Radio::set_volume(int percent) {
    volume_ = std::max(0, std::min(100, percent));
    want_volume_ = volume_;
}

std::string Radio::stream_title(const std::string& meta) {
    size_t a = meta.find("StreamTitle='");
    if (a == std::string::npos) return "";
    a += 13;
    size_t b = meta.find("';", a);
    if (b == std::string::npos) b = meta.rfind('\'');
    if (b == std::string::npos || b < a) return "";
    std::string t = meta.substr(a, b - a);
    while (!t.empty() && (t.back() == ' ' || t.back() == '-')) t.pop_back();
    return t;
}

void Radio::deicy(IcyState& st, const char* data, size_t n, std::string& audio, std::vector<std::string>& metas) {
    if (st.metaint <= 0) {
        audio.append(data, n);
        return;
    }
    size_t i = 0;
    while (i < n) {
        if (st.left > 0) {  // audio
            size_t take = std::min<size_t>(st.left, n - i);
            audio.append(data + i, take);
            i += take;
            st.left -= long(take);
        } else if (st.meta_len < 0) {  // the length byte
            st.meta_len = static_cast<unsigned char>(data[i++]) * 16;
            st.meta.clear();
            if (st.meta_len == 0) {
                st.meta_len = -1;
                st.left = st.metaint;
            }
        } else {  // the metadata block
            size_t take = std::min<size_t>(size_t(st.meta_len) - st.meta.size(), n - i);
            st.meta.append(data + i, take);
            i += take;
            if (st.meta.size() == size_t(st.meta_len)) {
                std::string m = st.meta;
                m.erase(std::find(m.begin(), m.end(), '\0'), m.end());
                metas.push_back(m);
                st.meta_len = -1;
                st.left = st.metaint;
            }
        }
    }
}

namespace {

pid_t spawn(const std::vector<std::string>& args, int in_fd, int out_fd, bool shell) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (in_fd >= 0) posix_spawn_file_actions_adddup2(&fa, in_fd, 0);
    if (out_fd >= 0) posix_spawn_file_actions_adddup2(&fa, out_fd, 1);
    else posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    std::vector<std::string> a = shell ? std::vector<std::string>{"sh", "-c", args[0]} : args;
    std::vector<char*> argv;
    for (auto& s : a) argv.push_back(const_cast<char*>(s.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    int rc;
    {
        std::lock_guard<std::mutex> env(env_lock());
        rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    }
    posix_spawn_file_actions_destroy(&fa);
    return rc == 0 ? pid : -1;
}

int reap(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// One header line from the stream, without its line end. False at the end.
bool read_line(int fd, std::string& line) {
    line.clear();
    char c;
    while (true) {
        ssize_t r = read(fd, &c, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        if (c == '\n') break;
        if (line.size() > 8192) return false;
        line += c;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
}

}  // namespace

void Radio::run(Station s, unsigned gen) {
    bool insecure = false;
    int tries = 0;
    const char* custom = std::getenv("SPARK_RADIO_PLAYER");  // tests: a shell command reading stdin
    while (gen_ == gen) {
        if (state_ != State::Connecting) set_state(State::Connecting);
        int pfd[2];
        if (pipe(pfd) != 0) return set_state(State::Error, "Couldn't start the radio.");
        std::vector<std::string> args = {"curl", "-sS", "-i", "-L", "--connect-timeout", "10",
                                         "-A", "Spark/" SPARK_VERSION, "-H", "Icy-MetaData: 1"};
        if (insecure) args.push_back("-k");
        args.push_back(s.url);
        pid_t cpid = spawn(args, -1, pfd[1], false);
        close(pfd[1]);
        if (cpid < 0) {
            close(pfd[0]);
            return set_state(State::Error, "curl is missing.");
        }
        curl_pid_ = cpid;
        if (gen_ != gen) kill(cpid, SIGTERM);

        // The headers; after redirects, the last block is the station's.
        int status = 0;
        long metaint = 0;
        std::string type, line;
        bool got = false;
        while (read_line(pfd[0], line)) {
            if (line.rfind("HTTP/", 0) == 0 || line.rfind("ICY ", 0) == 0) {
                size_t sp = line.find(' ');
                status = std::atoi(line.c_str() + sp + 1);
                type.clear();
                metaint = 0;
                continue;
            }
            if (line.empty()) {
                if (status >= 300 && status < 400) continue;  // curl follows; another block comes
                if (status == 100) continue;
                got = true;
                break;
            }
            size_t c = line.find(':');
            if (c == std::string::npos) continue;
            std::string k = lower(line.substr(0, c)), v = line.substr(c + 1);
            while (!v.empty() && v[0] == ' ') v.erase(0, 1);
            if (k == "content-type") type = lower(v);
            if (k == "icy-metaint") metaint = std::atol(v.c_str());
        }

        std::string err;
        if (!got) {
            close(pfd[0]);
            int rc = reap(cpid);
            curl_pid_ = 0;
            if (gen_ != gen) return;
            if ((rc == 60 || rc == 77 || rc == 35) && !insecure) {  // MiSTer's certificates can be old
                insecure = true;
                continue;
            }
            err = rc == 6 || rc == 7 || rc == 28 ? "Can't reach the station. Is the MiSTer online?"
                                                 : "The station didn't answer.";
        } else if (status != 200) {
            err = "The station answered " + std::to_string(status) + ".";
        } else if (!type.empty() && type.find("mpeg") == std::string::npos && type.find("mp3") == std::string::npos &&
                   type.find("octet-stream") == std::string::npos) {
            err = "This station isn\xE2\x80\x99t an MP3 stream (" + type.substr(0, type.find(';')) + ").";
        }
        if (!err.empty()) {
            if (got) {
                kill(cpid, SIGTERM);
                close(pfd[0]);
                reap(cpid);
                curl_pid_ = 0;
            }
            if (gen_ != gen) return;
            std::fprintf(stderr, "spark: radio: %s %s\n", s.name.c_str(), err.c_str());
            return set_state(State::Error, err);
        }

        // Play: audio to the player's stdin, titles to the screen.
        IcyState icy;
        icy.metaint = icy.left = metaint;
        int applied = -1, in_fd = -1;
        pid_t ppid = 0;
        auto start_player = [&]() {
            applied = want_volume_;
            int ip[2];
            if (pipe(ip) != 0) return false;
            fcntl(ip[1], F_SETFD, FD_CLOEXEC);
            pid_t p;
            if (custom && *custom) {
                setenv("SPARK_RADIO_VOLUME", std::to_string(applied).c_str(), 1);
                p = spawn({custom}, ip[0], -1, true);
            } else {
                long scale = 32768L * applied / 100;
                p = spawn({"mpg123", "-q", "-f", std::to_string(scale), "-"}, ip[0], -1, false);
            }
            close(ip[0]);
            if (p < 0) {
                close(ip[1]);
                return false;
            }
            ppid = p;
            player_pid_ = p;
            in_fd = ip[1];
            return true;
        };
        auto stop_player = [&]() {
            if (in_fd >= 0) close(in_fd);
            in_fd = -1;
            if (ppid > 0) {
                kill(ppid, SIGTERM);
                reap(ppid);
            }
            ppid = 0;
            player_pid_ = 0;
        };
        bool broke = false;
        if (!start_player()) {
            err = "mpg123 isn\xE2\x80\x99t on this MiSTer.";
            broke = true;
        }
        char buf[16384];
        std::string audio;
        std::vector<std::string> metas;
        long long played = 0;
        auto volume_at = std::chrono::steady_clock::now();
        int pending_volume = applied;
        while (!broke && gen_ == gen) {
            ssize_t r = read(pfd[0], buf, sizeof buf);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            audio.clear();
            metas.clear();
            deicy(icy, buf, size_t(r), audio, metas);
            for (const std::string& m : metas) {
                std::string t = stream_title(m);
                if (t.empty()) continue;
                std::lock_guard<std::mutex> l(mu_);
                if (t != title_) {
                    title_ = t;
                    changed_ = true;
                }
            }
            if (!audio.empty() && state_ != State::Playing) {
                state_ = State::Playing;
                changed_ = true;
            }
            // A new volume: wait until the presses stop, then restart the player.
            if (want_volume_ != pending_volume) {
                pending_volume = want_volume_;
                volume_at = std::chrono::steady_clock::now();
            }
            if (pending_volume != applied && std::chrono::steady_clock::now() - volume_at > std::chrono::milliseconds(400)) {
                stop_player();
                if (!start_player()) {
                    err = "mpg123 isn\xE2\x80\x99t on this MiSTer.";
                    broke = true;
                    break;
                }
            }
            size_t off = 0;
            while (off < audio.size() && in_fd >= 0) {
                ssize_t w = write(in_fd, audio.data() + off, audio.size() - off);
                if (w < 0 && errno == EINTR) continue;
                if (w <= 0) {
                    err = "The sound stopped (mpg123 quit).";
                    broke = true;
                    break;
                }
                off += size_t(w);
            }
            played += r;
            if (played > 256 * 1024) tries = 0;  // it's been playing a while: a later drop is new
        }
        kill(cpid, SIGTERM);
        close(pfd[0]);
        reap(cpid);
        curl_pid_ = 0;
        stop_player();
        if (gen_ != gen) return;
        if (broke) {
            std::fprintf(stderr, "spark: radio: %s\n", err.c_str());
            return set_state(State::Error, err);
        }
        // The stream ended: try again a few times.
        if (++tries > 3) return set_state(State::Error, "The station stopped sending.");
        std::fprintf(stderr, "spark: radio: %s ended, reconnecting\n", s.name.c_str());
        set_state(State::Connecting);
        for (int i = 0; i < 30 && gen_ == gen; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

}  // namespace spark
