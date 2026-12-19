// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "updates.h"
#include "net.h"

#include "screenscraper.h"  // Json
#include "settings.h"

#include <fcntl.h>
#include <ftw.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

extern char** environ;

namespace spark {

namespace {

const char* kDbId = "spark_mister";
const char* kDbUrl = "https://raw.githubusercontent.com/ilfordhp50/spark-mister/db/spark_db.json";

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// curl url -> dest. Returns curl's exit code (-1 if it couldn't run).
// The certificate check is never skipped here: the MD5 sums come from the
// same download as the files, so only the check proves they're GitHub's.
int fetch(const std::string& url, const std::string& dest) {
    std::vector<std::string> args = {"curl", "-sfL", "--connect-timeout", "10", "--max-time", "300", "-o", dest};
    add_tls_args(args, false);
    args.push_back(url);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    pid_t pid;
    {
        std::lock_guard<std::mutex> env(env_lock());
        if (posix_spawnp(&pid, "curl", nullptr, nullptr, argv.data(), environ) != 0) return -1;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// What to tell the user when curl fails.
std::string curl_problem(int rc, const char* what) {
    if (rc == 60 || rc == 77)
        return std::string("Can\xE2\x80\x99t check GitHub\xE2\x80\x99s certificate, so Spark won\xE2\x80\x99t ") + what +
               ". Run update_all once from the Scripts menu, or copy the newest Spark zip to the SD card.";
    return std::string("Can\xE2\x80\x99t reach GitHub (curl ") + std::to_string(rc) + ")";
}

// ---- MD5 (RFC 1321) ----
struct Md5 {
    uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;
    uint64_t len = 0;
    unsigned char buf[64];
    size_t used = 0;

    static uint32_t rol(uint32_t x, int s) { return (x << s) | (x >> (32 - s)); }
    void block(const unsigned char* p) {
        static const uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static const int S[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        uint32_t M[16];
        for (int i = 0; i < 16; ++i)
            M[i] = uint32_t(p[i * 4]) | uint32_t(p[i * 4 + 1]) << 8 | uint32_t(p[i * 4 + 2]) << 16 |
                   uint32_t(p[i * 4 + 3]) << 24;
        uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            uint32_t F;
            int g;
            if (i < 16) F = (B & C) | (~B & D), g = i;
            else if (i < 32) F = (D & B) | (~D & C), g = (5 * i + 1) % 16;
            else if (i < 48) F = B ^ C ^ D, g = (3 * i + 5) % 16;
            else F = C ^ (B | ~D), g = (7 * i) % 16;
            uint32_t t = D;
            D = C;
            C = B;
            B = B + rol(A + F + K[i] + M[g], S[i]);
            A = t;
        }
        a += A, b += B, c += C, d += D;
    }
    void add(const unsigned char* p, size_t n) {
        len += n;
        while (n) {
            size_t k = std::min(n, 64 - used);
            std::memcpy(buf + used, p, k);
            used += k, p += k, n -= k;
            if (used == 64) {
                block(buf);
                used = 0;
            }
        }
    }
    std::string hex() {
        uint64_t bits = len * 8;
        unsigned char pad = 0x80;
        add(&pad, 1);
        unsigned char z = 0;
        while (used != 56) add(&z, 1);
        unsigned char l[8];
        for (int i = 0; i < 8; ++i) l[i] = (unsigned char)(bits >> (8 * i));
        add(l, 8);
        char out[33];
        uint32_t w[4] = {a, b, c, d};
        for (int i = 0; i < 16; ++i) std::snprintf(out + i * 2, 3, "%02x", (w[i / 4] >> (8 * (i % 4))) & 0xFF);
        return out;
    }
};

bool safe_rel_path(const std::string& p) {
    if (p.empty() || p[0] == '/' || p.find("..") != std::string::npos) return false;
    return p.rfind("spark/", 0) == 0 || p.rfind("Scripts/spark", 0) == 0;
}

void mkdirs_for(const std::string& file) {
    for (size_t i = 1; i < file.size(); ++i)
        if (file[i] == '/') mkdir(file.substr(0, i).c_str(), 0755);
}

}  // namespace

Updater::Updater(std::string root, std::string spark_dir) : root_(std::move(root)), spark_dir_(std::move(spark_dir)) {
    const char* base = std::getenv("SPARK_UPDATE_BASE");
    base_url = base && *base ? base : "https://raw.githubusercontent.com/ilfordhp50/spark-mister/db";
    const char* tbase = std::getenv("SPARK_UPDATE_TEST_BASE");
    test_base_url = tbase && *tbase ? tbase : "https://raw.githubusercontent.com/ilfordhp50/spark-mister/db-test";
    const char* cur = std::getenv("SPARK_UPDATE_CURRENT");
    current_ = cur && *cur ? cur : SPARK_VERSION;
}

void Updater::set_test_builds(bool on) {
    State s = state_;
    if (s == State::Checking || s == State::Installing) return;
    test_ = on;
    going_back_ = false;
    if (s != State::Installed) state_ = State::Idle;
}

Updater::~Updater() { join(); }

void Updater::join() {
    if (thread_.joinable()) thread_.join();
}

std::string Updater::latest() const {
    std::lock_guard<std::mutex> l(mu_);
    return latest_;
}
std::string Updater::notes() const {
    std::lock_guard<std::mutex> l(mu_);
    return notes_;
}
std::string Updater::error() const {
    std::lock_guard<std::mutex> l(mu_);
    return error_;
}

void Updater::fail(const std::string& why) {
    {
        std::lock_guard<std::mutex> l(mu_);
        error_ = why;
    }
    std::fprintf(stderr, "spark: update: %s\n", why.c_str());
    state_ = State::Failed;
}

bool Updater::newer(const std::string& a0, const std::string& b0) {
    // "0.2.0-test.14" compares as 0.2.0.14: after 0.2.0, before 0.2.1.
    auto norm = [](std::string v) {
        size_t t = v.find("-test.");
        if (t != std::string::npos) v.replace(t, 6, ".");
        return v;
    };
    std::istringstream x(norm(a0)), y(norm(b0));
    for (int i = 0; i < 4; ++i) {
        long p = 0, q = 0;
        std::string s, t;
        if (std::getline(x, s, '.')) p = std::atol(s.c_str());
        if (std::getline(y, t, '.')) q = std::atol(t.c_str());
        if (p != q) return p > q;
    }
    return false;
}

std::string Updater::md5_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    Md5 m;
    std::vector<char> buf(65536);
    while (f) {
        f.read(buf.data(), std::streamsize(buf.size()));
        if (f.gcount() > 0) m.add(reinterpret_cast<unsigned char*>(buf.data()), size_t(f.gcount()));
    }
    return m.hex();
}

void Updater::check() {
    State s = state_;
    if (s == State::Checking || s == State::Installing) return;
    join();
    state_ = State::Checking;
    thread_ = std::thread([this] { run_check(); });
}

void Updater::install() {
    if (state_ != State::Available) return;
    join();
    state_ = State::Installing;
    thread_ = std::thread([this] { run_install(); });
}

void Updater::run_check() {
    std::string tmp = spark_dir_ + "/spark_version.json.part";
    int rc = fetch(base() + "/spark_version.json", tmp);
    std::string body = read_file(tmp);
    std::remove(tmp.c_str());
    if (rc != 0)
        return fail(rc == 22 ? (test_ ? "No test build published yet" : "No release published yet")
                             : curl_problem(rc, "check for updates"));
    Json j;
    if (!Json::parse(body, j) || j["version"].text().empty()) return fail("Odd answer from GitHub");
    std::string v = j["version"].text();
    {
        std::lock_guard<std::mutex> l(mu_);
        latest_ = v;
        notes_ = j["notes"].text();
    }
    std::fprintf(stderr, "spark: update: newest %s is %s, this is %s\n", test_ ? "test build" : "release", v.c_str(),
                 current_.c_str());
    // Back from a test build to the release, even though it's older.
    going_back_ = !test_ && is_test(current_) && v != current_;
    state_ = newer(v, current_) || going_back_ ? State::Available : State::UpToDate;
}

void Updater::run_install() {
    std::string tmp = spark_dir_ + "/spark_db.json.part";
    int rc = fetch(base() + "/spark_db.json", tmp);
    std::string body = read_file(tmp);
    std::remove(tmp.c_str());
    if (rc != 0) return fail(curl_problem(rc, "download the update"));
    Json db;
    if (!Json::parse(body, db)) return fail("Odd answer from GitHub");
    const Json& files = db["files"];
    total_ = int(files.fields.size());
    done_ = 0;
    std::vector<std::pair<std::string, std::string>> ready;  // .new file, final path
    auto cleanup = [&] {
        for (auto& r : ready) std::remove(r.first.c_str());
    };
    for (const auto& f : files.fields) {
        const std::string& rel = f.first;
        if (!safe_rel_path(rel)) {
            cleanup();
            return fail("Unexpected file in the update: " + rel);
        }
        std::string dest = root_ + "/" + rel, part = dest + ".new";
        std::string want = f.second["hash"].text();
        if (Updater::md5_file(dest) == want) {  // already this version
            ++done_;
            continue;
        }
        mkdirs_for(dest);
        rc = fetch(f.second["url"].text(), part);
        if (rc != 0 || md5_file(part) != want) {
            std::remove(part.c_str());
            cleanup();
            return fail(rc ? curl_problem(rc, "download the update") : "A file didn't check out: " + rel);
        }
        ready.emplace_back(part, dest);
        ++done_;
    }
    // Everything checked out: swap the files in, Spark itself last.
    std::stable_sort(ready.begin(), ready.end(), [](const auto& x, const auto& y) {
        bool xs = x.second.size() >= 12 && x.second.compare(x.second.size() - 12, 12, "/spark/spark") == 0;
        bool ys = y.second.size() >= 12 && y.second.compare(y.second.size() - 12, 12, "/spark/spark") == 0;
        return !xs && ys;
    });
    for (auto& r : ready) {
        chmod(r.first.c_str(), 0755);
        if (std::rename(r.first.c_str(), r.second.c_str()) != 0) {
            cleanup();
            return fail("Couldn't replace " + r.second);
        }
    }
    sync();
    std::fprintf(stderr, "spark: update: installed %s (%d files changed)\n", latest().c_str(), int(ready.size()));
    state_ = State::Installed;
}

// ---- downloader.ini --------------------------------------------------------

bool Updater::update_all_enabled(const std::string& root) {
    std::ifstream f(root + "/downloader.ini");
    std::string line;
    while (std::getline(f, line))
        if (line.find(std::string("[") + kDbId + "]") != std::string::npos) return true;
    return false;
}

bool Updater::set_update_all(const std::string& root, bool on) {
    std::string path = root + "/downloader.ini";
    std::vector<std::string> lines;
    {
        std::ifstream f(path);
        std::string line;
        bool skip = false;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string t = line;
            while (!t.empty() && (t[0] == ' ' || t[0] == '\t')) t.erase(0, 1);
            if (!t.empty() && t[0] == '[') skip = t == std::string("[") + kDbId + "]";
            if (!skip) lines.push_back(line);
        }
    }
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (on) {
        if (!lines.empty()) lines.push_back("");
        lines.push_back(std::string("[") + kDbId + "]");
        lines.push_back(std::string("db_url = ") + kDbUrl);
    }
    std::string tmp = path + ".spark-tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        for (auto& l : lines) out << l << "\n";
        if (!out) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

void Updater::uninstall(const std::string& root, const std::string& spark_dir) {
    set_boot_start(root, false);
    if (update_all_enabled(root)) set_update_all(root, false);
    std::remove((root + "/Scripts/spark.sh").c_str());
    std::remove((root + "/Scripts/spark_autostart.sh").c_str());
    nftw(
        spark_dir.c_str(),
        [](const char* p, const struct stat*, int, struct FTW*) { return std::remove(p) == 0 ? 0 : 0; }, 16,
        FTW_DEPTH | FTW_PHYS);
    sync();
    std::fprintf(stderr, "spark: uninstalled\n");
}

}  // namespace spark
