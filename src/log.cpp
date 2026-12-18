// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>

namespace spark {

std::atomic<bool> g_log_keys{false};

namespace {

constexpr size_t kMaxBytes = 1024 * 1024;
constexpr size_t kTailLines = 500;

std::mutex mu;
std::deque<std::string> tail;
std::thread reader;
std::atomic<bool> reader_done{false};
int out_fd = -1;     // where lines end up (the log file)
int saved_err = -1;  // stderr before Spark took it over
std::string path;
size_t written = 0;
int last_day = -1;
const auto t0 = std::chrono::steady_clock::now();

std::string stamp() {
    std::time_t now = std::time(nullptr);
    char buf[40];
    if (now >= 1577836800) {  // the clock is set (after 2020)
        std::tm tm{};
        localtime_r(&now, &tm);
        std::strftime(buf, sizeof buf, "[%H:%M:%S] ", &tm);
    } else {
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::snprintf(buf, sizeof buf, "[+%.1fs] ", t);
    }
    return buf;
}

void write_all(int fd, const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = ::write(fd, s.data() + off, s.size() - off);
        if (n <= 0) return;
        off += size_t(n);
    }
}

bool same_file(int fd, const std::string& p) {
    struct stat a{}, b{};
    return !p.empty() && fstat(fd, &a) == 0 && stat(p.c_str(), &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

// Past the limit: spark.log becomes spark.log.old and a new spark.log starts.
void rotate() {
    if (!same_file(out_fd, path)) {
        written = 0;  // not our file (a test, a terminal): never rotate it
        return;
    }
    bool stdout_too = same_file(STDOUT_FILENO, path);
    std::string old = path + ".old";
    std::rename(path.c_str(), old.c_str());
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return;
    dup2(fd, out_fd);
    if (stdout_too) dup2(fd, STDOUT_FILENO);
    close(fd);
    written = 0;
    write_all(out_fd, stamp() + "spark: log continued from spark.log.old (it passed 1 MB)\n");
}

void add_line(std::string line) {
    std::time_t now = std::time(nullptr);
    if (now >= 1577836800) {
        std::tm tm{};
        localtime_r(&now, &tm);
        if (tm.tm_yday != last_day) {  // a date line at the start and when the day changes
            last_day = tm.tm_yday;
            char d[48];
            std::strftime(d, sizeof d, "--- %A %d %B %Y ---\n", &tm);
            write_all(out_fd, d);
            written += std::strlen(d);
        }
    }
    line = stamp() + line + "\n";
    write_all(out_fd, line);
    written += line.size();
    {
        std::lock_guard<std::mutex> lk(mu);
        tail.push_back(line.substr(0, line.size() - 1));
        while (tail.size() > kTailLines) tail.pop_front();
    }
    if (written > kMaxBytes) rotate();
}

void run(int in) {
    std::string buf;
    char chunk[4096];
    auto synced = std::chrono::steady_clock::now();
    for (;;) {
        ssize_t n = ::read(in, chunk, sizeof chunk);
        if (n <= 0) break;
        buf.append(chunk, size_t(n));
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            add_line(buf.substr(0, nl));
            buf.erase(0, nl + 1);
        }
        // Keep the card up to date (a freeze before a reboot should still be in the log),
        // but not on every line: the SD card is slow.
        auto now = std::chrono::steady_clock::now();
        if (now - synced > std::chrono::seconds(1)) {
            fsync(out_fd);
            synced = now;
        }
    }
    if (!buf.empty()) add_line(buf);
    fsync(out_fd);
    close(in);
    reader_done = true;
}

}  // namespace

void log_start(const std::string& log_path) {
    if (out_fd >= 0) return;
    int p[2];
    if (pipe(p) != 0) return;
    path = log_path;
    saved_err = dup(STDERR_FILENO);
    out_fd = dup(STDERR_FILENO);
    struct stat st{};
    if (fstat(out_fd, &st) == 0 && S_ISREG(st.st_mode)) written = size_t(st.st_size);
    fflush(stderr);
    dup2(p[1], STDERR_FILENO);
    close(p[1]);
    fcntl(p[0], F_SETFD, FD_CLOEXEC);
    setvbuf(stderr, nullptr, _IOLBF, 0);
    reader = std::thread(run, p[0]);
}

void log_stop() {
    if (out_fd < 0) return;
    fflush(stderr);
    dup2(saved_err, STDERR_FILENO);  // closes the pipe's write end: the reader finishes
    close(saved_err);
    // A program Spark started (curl, mpg123) may still hold the pipe open: don't wait for it long.
    for (int i = 0; i < 50 && !reader_done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (reader.joinable()) {
        if (reader_done) {
            reader.join();
            close(out_fd);
        } else {
            reader.detach();
        }
    }
    out_fd = saved_err = -1;
}

std::vector<std::string> log_tail(int n) {
    std::lock_guard<std::mutex> lk(mu);
    int from = std::max(0, int(tail.size()) - n);
    return std::vector<std::string>(tail.begin() + from, tail.end());
}

}  // namespace spark
