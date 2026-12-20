// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pictures.h"
#include "web.h"
#include "gfx.h"
#include "stb_image.h"
#include "log.h"

#include "boxart.h"

#include "consoles.h"

#include "library.h"
#include "metadata.h"
#include "radio.h"
#include "screenscraper.h"
#include "zip.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>

extern const uint8_t web_index_html[];
extern const size_t web_index_html_size;

#ifndef SPARK_VERSION
#define SPARK_VERSION "0"
#endif

namespace spark {

namespace {
bool wall_id_ok(const std::string& id) {
    return !id.empty() && id.size() <= 24 &&
           id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
}
}  // namespace

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ext_of(const std::string& name) {
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? "" : lower(name.substr(dot));
}

std::string stem_of(const std::string& name) {
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

bool is_dir(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool exists(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

long long file_size(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0 ? (long long)st.st_size : -1;
}

std::vector<std::string> list_dir(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.') out.push_back(e->d_name);
        closedir(d);
    }
    return out;
}

void mkdirs(const std::string& path) {
    for (size_t p = 1; p <= path.size(); ++p)
        if (p == path.size() || path[p] == '/') mkdir(path.substr(0, p).c_str(), 0755);
}

std::string json_str(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += char(c);
        } else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", c);
            out += b;
        } else {
            out += char(c);
        }
    }
    return out + "\"";
}

std::string url_decode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else if (s[i] == '+') {
            out += ' ';
        } else {
            out += s[i];
        }
    }
    return out;
}

// A name that's safe as one file on the SD card's FAT file system.
std::string safe_name(const std::string& in) {
    std::string base = in.substr(in.find_last_of("/\\") + 1);
    std::string out;
    for (unsigned char c : base) {
        if (c < 0x20 || std::strchr("<>:\"|?*", c)) out += '_';
        else out += char(c);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && (out.front() == ' ' || out.front() == '.')) out.erase(0, 1);
    if (out.size() > 200) out = out.substr(0, 200 - ext_of(out).size()) + ext_of(out);
    return out;
}

int system_index(const std::string& id) {
    const auto& sys = Library::systems();
    for (size_t i = 0; i < sys.size(); ++i)
        if (sys[i].id == id) return int(i);
    return -1;
}

// games/<the folder this system uses on this card>, matching an existing
// folder ignoring case, else the system's usual folder name.
std::string games_folder(const std::string& root, const System& s) {
    std::vector<std::string> have = list_dir(root + "/games");
    for (const std::string& want : s.folders)
        for (const std::string& h : have)
            if (lower(h) == lower(want) && is_dir(root + "/games/" + h)) return "games/" + h;
    return "games/" + (s.folders.empty() ? s.id : s.folders[0]);
}

Placement for_system(const std::string& root, const std::string& id, const std::string& name) {
    Placement p;
    p.name = name;
    if (id == "mame") {
        p.folder = "games/mame";
        p.label = "Arcade ROM set";
        return p;
    }
    if (id == "Arcade") {
        p.folder = "_Arcade";
        p.label = "Arcade";
        return p;
    }
    int si = system_index(id);
    if (si < 0) return p;
    const System& s = Library::systems()[si];
    p.folder = games_folder(root, s);
    p.label = s.name;
    // Spark (and its MGLs) know Atari 2600 games as .a26.
    if (id == "Atari2600" && ext_of(name) == ".bin") p.name = stem_of(name) + ".a26";
    return p;
}

std::vector<std::pair<std::string, std::string>> all_options() {
    std::vector<std::pair<std::string, std::string>> o;
    for (const System& s : Library::systems())
        if (!s.arcade) o.emplace_back(s.id, s.name);
    o.emplace_back("mame", "Arcade ROM set (games/mame)");
    return o;
}

// System ids by game file extension (".bin" left out: too many systems use it).
std::map<std::string, std::set<std::string>> ext_systems() {
    std::map<std::string, std::set<std::string>> m;
    for (const System& s : Library::systems())
        for (const LoadRule& r : s.rules)
            for (const std::string& e : r.extensions)
                if (e != ".bin") m[e].insert(s.id);
    return m;
}

bool cd_sync(const std::string& path) {
    unsigned char b[12] = {};
    std::ifstream f(path, std::ios::binary);
    f.read(reinterpret_cast<char*>(b), 12);
    if (f.gcount() < 12 || b[0] != 0 || b[11] != 0) return false;
    for (int i = 1; i < 11; ++i)
        if (b[i] != 0xFF) return false;
    return true;
}

bool sega_header(const std::string& path) {
    char b[4] = {};
    std::ifstream f(path, std::ios::binary);
    f.seekg(0x100);
    f.read(b, 4);
    return f.gcount() == 4 && std::memcmp(b, "SEGA", 4) == 0;
}

// Is `name` a track listed in one of the .cue files in games/<PSX folder>?
bool listed_in_cue(const std::string& root, const std::string& name) {
    int si = system_index("PSX");
    if (si < 0) return false;
    std::string dir = root + "/" + games_folder(root, Library::systems()[si]);
    std::vector<std::string> dirs = {dir};
    for (const std::string& e : list_dir(dir))
        if (is_dir(dir + "/" + e)) dirs.push_back(dir + "/" + e);
    for (const std::string& d : dirs)
        for (const std::string& e : list_dir(d)) {
            if (ext_of(e) != ".cue") continue;
            std::ifstream f(d + "/" + e);
            std::string line;
            while (std::getline(f, line))
                if (line.find(name) != std::string::npos) return true;
        }
    return false;
}

struct BiosName {
    const char* file;
    const char* system;  // system id
    long long size;      // 0 = any
    const char* save_as; // nullptr = keep the name
};

const BiosName kBios[] = {
    {"boot.rom", "PSX", 524288, nullptr},
    {"scph1001.bin", "PSX", 0, "boot.rom"},
    {"scph5501.bin", "PSX", 0, "boot.rom"},
    {"scph7001.bin", "PSX", 0, "boot.rom"},
    {"scph101.bin", "PSX", 0, "boot.rom"},
    {"boot.rom", "GBA", 16384, nullptr},
    {"gba_bios.bin", "GBA", 0, "boot.rom"},
    {"000-lo.lo", "NeoGeo", 0, nullptr},
    {"sfix.sfix", "NeoGeo", 0, nullptr},
    {"sm1.sm1", "NeoGeo", 0, nullptr},
    {"sp-s2.sp1", "NeoGeo", 0, nullptr},
    {"sp-s.sp1", "NeoGeo", 0, nullptr},
    {"sp-u2.sp1", "NeoGeo", 0, nullptr},
    {"sp-e.sp1", "NeoGeo", 0, nullptr},
    {"sp-j2.sp1", "NeoGeo", 0, nullptr},
    {"neo-epo.sp1", "NeoGeo", 0, nullptr},
    {"vs-bios.rom", "NeoGeo", 0, nullptr},
};

bool is_neogeo_system_bios(const std::string& n) {
    return ext_of(n) == ".sp1" || n.rfind("uni-bios", 0) == 0 || n == "vs-bios.rom" || n == "asia-s3.rom";
}

}  // namespace

Placement place_as(const std::string& root, const std::string& name, const std::string& option) {
    return for_system(root, option, name);
}

Placement place_upload(const std::string& root, const std::string& path, const std::string& name) {
    std::string lname = lower(name), ext = ext_of(name);
    long long size = file_size(path);

    // BIOS files, by name (and size where a name is shared).
    for (const BiosName& b : kBios) {
        if (lname != b.file || (b.size && b.size != size)) continue;
        Placement p = for_system(root, b.system, b.save_as ? b.save_as : lname);
        p.label += " BIOS";
        return p;
    }
    if (lname.rfind("uni-bios", 0) == 0 && ext == ".rom") {
        Placement p = for_system(root, "NeoGeo", name);
        p.label += " BIOS";
        return p;
    }
    if (lname == "boot.rom") {
        Placement p;
        p.name = name;
        p.options = {{"PSX", "PlayStation BIOS"}, {"GBA", "Game Boy Advance BIOS"}};
        return p;
    }

    if (ext == ".mra") return for_system(root, "Arcade", name);

    auto by_ext = ext_systems();
    auto it = by_ext.find(ext);
    if (it != by_ext.end() && it->second.size() == 1) return for_system(root, *it->second.begin(), name);

    if (ext == ".bin") {
        if (cd_sync(path) || listed_in_cue(root, name)) return for_system(root, "PSX", name);
        if (sega_header(path)) return for_system(root, "Genesis", name);
        Placement p;
        p.name = name;
        p.options = {{"SNES", "Super Nintendo"}, {"Genesis", "Genesis / Mega Drive"},
                     {"TurboGrafx16", "TurboGrafx-16"}, {"Atari2600", "Atari 2600"}, {"PSX", "PlayStation (CD track)"}};
        return p;
    }

    if (ext == ".zip") {
        std::vector<std::string> inner;
        if (zip_list(path, inner)) {
            std::set<std::string> found;
            bool cd = false;
            for (const std::string& n : inner) {
                auto e = by_ext.find(ext_of(n));
                if (e != by_ext.end() && e->second.size() == 1) found.insert(*e->second.begin());
                if (ext_of(n) == ".cue") cd = true;
            }
            if (found.size() == 1 && !cd) return for_system(root, *found.begin(), name);
            if (found.empty()) {
                // No game files we know inside: likely an arcade or Neo Geo ROM set.
                Placement p;
                p.name = name;
                p.options = {{"mame", "Arcade ROM set (games/mame)"}, {"NeoGeo", "Neo Geo"}};
                for (auto& o : all_options())
                    if (o.first != "mame" && o.first != "NeoGeo") p.options.push_back(o);
                return p;
            }
        }
    }

    Placement p;
    p.name = name;
    p.options = all_options();
    return p;
}

std::vector<std::string> files_of_game(const std::string& root, const std::string& rel) {
    std::string low = lower(rel);
    size_t z = low.find(".zip/");
    if (z != std::string::npos) return {rel.substr(0, z + 4)};  // the zip holding it
    std::vector<std::string> out = {rel};
    if (ext_of(rel) == ".cue") {
        std::string dir = rel.substr(0, rel.find_last_of('/') + 1);
        std::ifstream f(root + "/" + rel);
        std::string line;
        while (std::getline(f, line)) {
            size_t a = line.find('"'), b = a == std::string::npos ? a : line.find('"', a + 1);
            if (lower(line).find("file") == std::string::npos || b == std::string::npos) continue;
            std::string track = line.substr(a + 1, b - a - 1);
            if (track.empty() || track.find('/') != std::string::npos || track.find('\\') != std::string::npos ||
                track.find("..") != std::string::npos)
                continue;
            if (exists(root + "/" + dir + track) && std::find(out.begin(), out.end(), dir + track) == out.end())
                out.push_back(dir + track);
        }
    }
    return out;
}

std::vector<BiosCheck> check_bios(const std::string& root) {
    std::vector<BiosCheck> out;
    auto folder = [&](const char* id) {
        int si = system_index(id);
        return si < 0 ? std::string("games/") + id : games_folder(root, Library::systems()[si]);
    };
    auto add = [&](const char* sys, const char* file, bool required, const char* note) {
        BiosCheck c;
        c.system = Library::systems()[system_index(sys)].name;
        c.file = file;
        c.folder = folder(sys);
        c.present = exists(root + "/" + c.folder + "/" + file);
        c.required = required;
        c.note = note;
        out.push_back(c);
    };
    add("PSX", "boot.rom", true, "PlayStation BIOS (e.g. scph1001.bin, renamed)");
    add("GBA", "boot.rom", false, "Optional: the core has a free BIOS built in");
    add("NeoGeo", "000-lo.lo", true, "");
    add("NeoGeo", "sfix.sfix", true, "");
    add("NeoGeo", "sm1.sm1", true, "");
    BiosCheck c;
    c.system = "Neo Geo";
    c.file = "System BIOS";
    c.folder = folder("NeoGeo");
    c.note = "sp-s2.sp1, uni-bios.rom or another .sp1";
    for (const std::string& n : list_dir(root + "/" + c.folder))
        if (is_neogeo_system_bios(lower(n))) c.present = true;
    out.push_back(c);
    return out;
}

std::string local_address() {
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return "";
    std::string best;
    int best_rank = 99;
    for (ifaddrs* a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & 1 /*IFF_UP*/)) continue;
        std::string name = a->ifa_name ? a->ifa_name : "";
        if (name == "lo") continue;
        char buf[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, buf, sizeof buf);
        int rank = name.rfind("eth", 0) == 0 ? 0 : name.rfind("wlan", 0) == 0 ? 1 : 2;
        if (rank < best_rank) {
            best_rank = rank;
            best = buf;
        }
    }
    freeifaddrs(list);
    return best;
}

// ---- server ---------------------------------------------------------------

WebServer::WebServer(std::string root, std::string spark_dir)
    : root_(std::move(root)), spark_dir_(std::move(spark_dir)), upload_dir_(spark_dir_ + "/uploads") {
    load_pin();
}

WebServer::~WebServer() { stop(); }

void WebServer::load_pin() {
    std::string path = spark_dir_ + "/web.ini";
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("pin=", 0) == 0) pin_ = line.substr(4);
    while (!pin_.empty() && std::isspace(static_cast<unsigned char>(pin_.back()))) pin_.pop_back();
    // A 4-digit PIN Spark made itself (older versions did) becomes 6 digits;
    // one the user typed into web.ini stays as it is.
    bool old_auto = false;
    {
        std::ifstream g(path);
        std::string first;
        std::getline(g, first);
        old_auto = pin_.size() == 4 && first.rfind("# PIN for Spark's upload page.", 0) == 0;
    }
    if (pin_.size() >= 4 && !old_auto) return;
    std::random_device rd;
    pin_ = std::to_string(100000 + rd() % 900000);
    if (old_auto) std::fprintf(stderr, "spark: upload page: new 6-digit PIN (it was 4 digits)\n");
    std::ofstream(path) << "# PIN for Spark's upload page. Delete this file for a new one.\npin=" << pin_ << "\n";
}

bool WebServer::start(int port) {
    stop();
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(uint16_t(port));
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(fd, 8) != 0) {
        close(fd);
        return false;
    }
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    // Leftovers of uploads cut off last time.
    for (const std::string& n : list_dir(upload_dir_)) std::remove((upload_dir_ + "/" + n).c_str());
    listen_fd_ = fd;
    port_ = port;
    stop_ = false;
    thread_ = std::thread([this] { accept_loop(); });
    std::fprintf(stderr, "spark: upload page on port %d\n", port);
    return true;
}

void WebServer::stop() {
    if (listen_fd_ < 0) return;
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    close(listen_fd_);
    listen_fd_ = -1;
    std::unique_lock<std::mutex> l(mu_);
    conn_cv_.wait_for(l, std::chrono::seconds(5), [&] { return connections_ == 0; });
}

void WebServer::set_status(const std::string& json) {
    std::lock_guard<std::mutex> l(mu_);
    status_ = json;
}

void WebServer::set_games(std::string json, std::map<std::string, std::string> art_by_path,
                          std::map<std::string, std::string> system_by_path) {
    std::lock_guard<std::mutex> l(mu_);
    games_json_ = std::move(json);
    games_ = std::move(art_by_path);
    game_systems_ = std::move(system_by_path);
}

std::string WebServer::last_added() const {
    std::lock_guard<std::mutex> l(mu_);
    return last_added_;
}

void WebServer::accept_loop() {
    while (!stop_) {
        sample_net();
        pollfd p{listen_fd_, POLLIN, 0};
        if (poll(&p, 1, 300) <= 0) continue;
        sockaddr_in from{};
        socklen_t from_len = sizeof from;
        int fd = accept(listen_fd_, reinterpret_cast<sockaddr*>(&from), &from_len);
        uint32_t peer = ntohl(from.sin_addr.s_addr);
        if (fd < 0) continue;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (connections_ >= 8) {
            close(fd);
            continue;
        }
        ++connections_;
        std::thread([this, fd, peer] {
            serve(fd, peer);
            close(fd);
            std::lock_guard<std::mutex> l(mu_);
            --connections_;
            conn_cv_.notify_all();
        }).detach();
    }
}

namespace {

void send_all(int fd, const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
        if (n <= 0) return;
        off += size_t(n);
    }
}

void reply(int fd, int code, const std::string& body, const char* type = "application/json") {
    const char* text = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 401 ? "Unauthorized"
                     : code == 404 ? "Not Found" : code == 413 ? "Payload Too Large" : code == 429 ? "Too Many Requests"
                     : code == 503 ? "Service Unavailable" : code == 507 ? "Insufficient Storage" : "Error";
    std::string h = "HTTP/1.1 " + std::to_string(code) + " " + text + "\r\nContent-Type: " + type +
                    "\r\nContent-Length: " + std::to_string(body.size()) +
                    "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    send_all(fd, h + body);
}

void reply_error(int fd, int code, const std::string& message) {
    reply(fd, code, "{\"ok\":false,\"error\":" + json_str(message) + "}");
}

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

namespace {

std::string query_param(const std::string& query, const std::string& key) {
    size_t p = 0;
    while (p <= query.size()) {
        size_t amp = query.find('&', p);
        std::string kv = query.substr(p, amp == std::string::npos ? std::string::npos : amp - p);
        size_t eq = kv.find('=');
        if (kv.substr(0, eq) == key) return eq == std::string::npos ? "" : url_decode(kv.substr(eq + 1));
        if (amp == std::string::npos) break;
        p = amp + 1;
    }
    return "";
}

// Saves and save states: <root>/saves and <root>/savestates, a few levels deep.
struct SaveFile {
    std::string rel;
    long long size = 0;
    long long mtime = 0;
};

void list_tree(const std::string& root, const std::string& rel, int depth, std::vector<SaveFile>& out) {
    if (depth > 3 || out.size() > 20000) return;
    for (const std::string& n : list_dir(root + "/" + rel)) {
        std::string r = rel + "/" + n;
        struct stat st{};
        if (stat((root + "/" + r).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) list_tree(root, r, depth + 1, out);
        else if (S_ISREG(st.st_mode)) out.push_back({r, (long long)st.st_size, (long long)st.st_mtime});
    }
}

bool remove_tree(const std::string& path) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return unlink(path.c_str()) == 0;
    bool ok = true;
    if (DIR* d = opendir(path.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n == "." || n == "..") continue;
            ok = remove_tree(path + "/" + n) && ok;
        }
        closedir(d);
    }
    return rmdir(path.c_str()) == 0 && ok;
}

bool is_save_path(const std::string& rel) {
    return (rel.rfind("saves/", 0) == 0 || rel.rfind("savestates/", 0) == 0) && rel.find("..") == std::string::npos &&
           rel.find("//") == std::string::npos && rel.find('\\') == std::string::npos;
}

uint32_t crc32_update(uint32_t crc, const unsigned char* p, size_t n) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    crc = ~crc;
    while (n--) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

void put16(std::string& s, unsigned v) {
    s += char(v & 0xFF);
    s += char((v >> 8) & 0xFF);
}
void put32(std::string& s, uint32_t v) {
    put16(s, v & 0xFFFF);
    put16(s, v >> 16);
}

}  // namespace

bool WebServer::read_request(int fd, Request& r, std::string& rest) {
    std::string buf;
    char chunk[4096];
    size_t end;
    while ((end = buf.find("\r\n\r\n")) == std::string::npos) {
        if (buf.size() > 16384) return false;
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return false;
        buf.append(chunk, size_t(n));
    }
    rest = buf.substr(end + 4);
    std::istringstream in(buf.substr(0, end));
    std::string line, target, version;
    std::getline(in, line);
    std::istringstream first(line);
    first >> r.method >> target >> version;
    size_t q = target.find('?');
    r.path = target.substr(0, q);
    r.query = q == std::string::npos ? "" : target.substr(q + 1);
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t c = line.find(':');
        if (c == std::string::npos) continue;
        std::string v = line.substr(c + 1);
        while (!v.empty() && v.front() == ' ') v.erase(0, 1);
        r.headers[lower(line.substr(0, c))] = v;
    }
    auto cl = r.headers.find("content-length");
    r.length = cl == r.headers.end() ? 0 : std::atoll(cl->second.c_str());
    return !r.method.empty();
}

void WebServer::serve(int fd, uint32_t peer) {
    timeval tv{30, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    Request r;
    std::string rest;
    if (!read_request(fd, r, rest)) return;

    if (r.method == "GET" && (r.path == "/" || r.path == "/index.html")) {
        reply(fd, 200, std::string(reinterpret_cast<const char*>(web_index_html), web_index_html_size),
              "text/html; charset=utf-8");
        return;
    }
    if (r.path.rfind("/api/", 0) != 0) {
        reply_error(fd, 404, "Not found");
        return;
    }

    // What's playing, for the Discord helper: no PIN (it only says the game's
    // name), and only when Settings > Network > Discord status is on.
    if (r.method == "GET" && r.path == "/api/now-playing") {
        std::string json;
        {
            std::lock_guard<std::mutex> l(mu_);
            json = now_playing_;
        }
        if (json.empty()) reply(fd, 200, "{\"ok\":true,\"enabled\":false}");
        else reply(fd, 200, json);
        return;
    }

    // The PIN, from a header (or ?pin= for a quick test in a browser).
    std::string pin;
    auto h = r.headers.find("x-spark-pin");
    if (h != r.headers.end()) pin = h->second;
    else pin = query_param(r.query, "pin");
    {
        std::lock_guard<std::mutex> l(mu_);
        PinTries& t = pin_tries_[peer];
        if (now_ms() < t.locked_until) {
            long long mins = (t.locked_until - now_ms() + 59999) / 60000;
            reply_error(fd, 429, "Too many wrong PINs from this device. Try again in " + std::to_string(mins) +
                                     (mins == 1 ? " minute." : " minutes."));
            return;
        }
        if (pin != pin_) {
            if (++t.bad >= 10) {
                t.bad = 0;
                long long mins = 1LL << std::min(t.rounds, 6);  // 1, 2, 4 ... 64, then an hour
                t.locked_until = now_ms() + std::min(mins, 60LL) * 60000;
                ++t.rounds;
                std::fprintf(stderr, "spark: upload page: too many wrong PINs from %u.%u.%u.%u; locked for %lld min\n",
                             peer >> 24, (peer >> 16) & 255, (peer >> 8) & 255, peer & 255, std::min(mins, 60LL));
            }
            reply_error(fd, 401, "Wrong PIN. Spark shows it in Settings > Network > Upload page.");
            return;
        }
        t.bad = 0;
        t.rounds = 0;
        for (auto it = pin_tries_.begin(); pin_tries_.size() > 64 && it != pin_tries_.end();)  // forget old, unlocked ones
            it = it->second.locked_until < now_ms() && it->second.rounds == 0 ? pin_tries_.erase(it) : std::next(it);
    }

    if (r.method == "GET" && r.path == "/api/live") {
        struct statvfs vs{};
        long long free_b = -1, total_b = -1;
        if (statvfs(root_.c_str(), &vs) == 0) {
            free_b = (long long)vs.f_bavail * (long long)vs.f_frsize;
            total_b = (long long)vs.f_blocks * (long long)vs.f_frsize;
        }
        std::string live;
        {
            std::lock_guard<std::mutex> l(mu_);
            live = live_;
        }
        reply(fd, 200, "{\"ok\":true,\"free_bytes\":" + std::to_string(free_b) + ",\"total_bytes\":" +
                           std::to_string(total_b) + ",\"live\":" + live + "}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/net") {
        reply(fd, 200, net_json());
        return;
    }
    if (r.method == "GET" && r.path == "/api/speed") {
        handle_speed_down(fd, std::atoll(query_param(r.query, "bytes").c_str()));
        return;
    }
    if (r.method == "POST" && r.path == "/api/speed") {
        handle_speed_up(fd, r, rest);
        return;
    }
    if (r.method == "GET" && r.path == "/api/saves") {
        handle_saves(fd);
        return;
    }
    if (r.method == "GET" && r.path == "/api/fm/list") {
        handle_fm_list(fd, query_param(r.query, "path"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/fm/download") {
        handle_fm_download(fd, query_param(r.query, "path"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/file") {
        handle_file(fd, query_param(r.query, "path"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/art") {
        handle_art(fd, query_param(r.query, "path"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/art/suggest") {
        handle_art_suggest(fd, query_param(r.query, "path"), query_param(r.query, "q"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/art/missing") {
        handle_art_missing(fd);
        return;
    }
    if (r.method == "GET" && r.path == "/api/wallpapers") {
        std::string out = "{\"ok\":true,\"walls\":{";
        bool first = true;
        for (const auto& w : read_wallpapers()) {
            out += std::string(first ? "" : ",") + json_str(w.first) + ":" + std::to_string(w.second);
            first = false;
        }
        reply(fd, 200, out + "}}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/wallpaper") {
        std::string id = query_param(r.query, "id");
        std::ifstream in(spark_dir_ + "/wallpapers/" + id + ".png", std::ios::binary);
        if (!wall_id_ok(id) || !in) {
            reply_error(fd, 404, "No picture");
            return;
        }
        std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        send_bytes(fd, "image/png", data, 0);
        return;
    }
    if (r.method == "GET" && r.path == "/api/picture") {  // ready-made wallpapers
        const uint8_t* data = nullptr;
        size_t size = 0;
        if (!picture(query_param(r.query, "name"), &data, &size)) {
            reply_error(fd, 404, "No picture");
            return;
        }
        send_bytes(fd, "image/png", std::string(reinterpret_cast<const char*>(data), size), 0);
        return;
    }
    if (r.method == "GET" && r.path == "/api/theme") {
        auto hex = [](unsigned v) {
            char b[16];
            std::snprintf(b, sizeof b, "\"#%06X\"", v & 0xFFFFFF);
            return std::string(b);
        };
        std::string out = "{\"ok\":true,\"bases\":[";
        bool first = true;
        for (const theme::Base& b : theme::bases()) {
            out += std::string(first ? "" : ",") + "{\"id\":\"" + b.id + "\",\"name\":" + json_str(b.name) +
                   ",\"bg\":" + hex(b.bg) + ",\"panel\":" + hex(b.panel) + ",\"accent\":" + hex(b.accent) +
                   ",\"text\":" + hex(b.text) + "}";
            first = false;
        }
        out += "],\"custom\":";
        std::ifstream f(spark_dir_ + "/theme.ini");
        std::map<std::string, std::string> kv;
        std::string line;
        while (std::getline(f, line)) {
            size_t eq = line.find('=');
            if (eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
        }
        if (kv.count("bg") && kv.count("panel") && kv.count("accent") && kv.count("text"))
            out += "{\"name\":" + json_str(kv["name"]) + ",\"bg\":" + json_str(kv["bg"]) + ",\"panel\":" +
                   json_str(kv["panel"]) + ",\"accent\":" + json_str(kv["accent"]) + ",\"text\":" + json_str(kv["text"]) +
                   "}";
        else
            out += "null";
        reply(fd, 200, out + "}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/prefs") {
        std::string out;
        {
            std::lock_guard<std::mutex> l(mu_);
            out = prefs_;
        }
        reply(fd, 200, out);
        return;
    }
    if (r.method == "GET" && r.path == "/api/radio") {
        std::string out = "{\"ok\":true,\"stations\":[";
        bool first = true;
        auto add = [&](const Station& s) {
            out += std::string(first ? "" : ",") + "{\"name\":" + json_str(s.name) + ",\"url\":" + json_str(s.url) +
                   ",\"about\":" + json_str(s.about) + ",\"own\":" + (s.own ? "true" : "false") + "}";
            first = false;
        };
        for (const Station& s : Radio::builtin()) add(s);
        for (const Station& s : Radio::load_own(spark_dir_)) add(s);
        reply(fd, 200, out + "]}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/details") {
        handle_details(fd);
        return;
    }
    if (r.method == "POST" && r.path == "/api/details/upload") {
        handle_details_upload(fd, r, rest);
        return;
    }
    if (r.method == "POST" && r.path == "/api/art/upload") {
        handle_art_upload(fd, r, rest);
        return;
    }
    if (r.method == "GET" && r.path == "/api/console") {
        handle_console(fd, query_param(r.query, "id"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/saves.zip") {
        handle_saves_zip(fd, query_param(r.query, "kind"), query_param(r.query, "folder"));
        return;
    }
    if (r.method == "GET" && r.path == "/api/activity") {
        std::string json;
        {
            std::lock_guard<std::mutex> l(mu_);
            json = activity_json_;
        }
        reply(fd, 200, "{\"ok\":true,\"activity\":" + json + "}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/games") {
        std::string json;
        {
            std::lock_guard<std::mutex> l(mu_);
            json = games_json_;
        }
        reply(fd, 200, "{\"ok\":true,\"games\":" + json + "}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/status") {
        reply(fd, 200, status_json());
        return;
    }
    // Spark's log: the last lines for the page, or the whole file to download.
    if (r.method == "GET" && r.path == "/api/log") {
        std::string j = "{\"ok\":true,\"lines\":[";
        bool first = true;
        for (const std::string& l : log_tail(400)) {
            j += (first ? "" : ",") + json_str(l);
            first = false;
        }
        reply(fd, 200, j + "]}");
        return;
    }
    if (r.method == "GET" && r.path == "/api/log/download") {
        std::string which = query_param(r.query, "which");
        bool old = which == "old", launches = which == "launch", r1 = which == "1retro";
        std::string path = spark_dir_ + (r1 ? "/1retro.log" : launches ? "/launch.log" : old ? "/spark.log.old" : "/spark.log");
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            reply_error(fd, 404, r1 ? "1Retro hasn't been set up yet." : launches ? "No games have been started yet." : old ? "There's no earlier log." : "There's no log yet.");
            return;
        }
        std::stringstream ss;
        ss << f.rdbuf();
        std::string body = ss.str();
        std::string h = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
                        std::to_string(body.size()) + "\r\nContent-Disposition: attachment; filename=\"" +
                        (r1 ? "1retro.log.txt" : launches ? "launch.log.txt" : old ? "spark.log.old.txt" : "spark.log.txt") +
                        "\"\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        send_all(fd, h);
        send_all(fd, body);
        return;
    }
    if (r.method == "POST" && r.path == "/api/upload") {
        handle_upload(fd, r, rest);
        return;
    }
    if (r.method == "POST" && r.path == "/api/fm/upload") {
        handle_fm_upload(fd, r, rest);
        return;
    }
    if (r.method == "POST" && r.path == "/api/wallpaper-image") {
        handle_wallpaper_image(fd, r, rest);
        return;
    }
    if (r.method == "POST" && r.path == "/api/restore") {
        handle_restore(fd, r, rest);
        return;
    }
    if (r.method == "GET" && r.path == "/api/backup") {
        std::string body = "{\"spark_backup\":1,\"version\":\"" SPARK_VERSION "\",\"files\":{";
        bool first = true;
        for (const std::string& name : backup_files()) {
            std::ifstream f(spark_dir_ + "/" + name, std::ios::binary);
            if (!f) continue;
            std::stringstream ss;
            ss << f.rdbuf();
            body += std::string(first ? "" : ",") + json_str(name) + ":" + json_str(ss.str());
            first = false;
        }
        body += "}}\n";
        char day[16] = "";
        time_t now = time(nullptr);
        strftime(day, sizeof day, "%Y-%m-%d", localtime(&now));
        send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
                         "\r\nContent-Disposition: attachment; filename=\"spark-backup-" + day +
                         ".json\"\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
        send_all(fd, body);
        return;
    }
    // Small JSON bodies.
    if (r.length > 65536) {
        reply_error(fd, 413, "Too big");
        return;
    }
    std::string body = rest;
    char chunk[4096];
    while ((long long)body.size() < r.length) {
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return;
        body.append(chunk, size_t(n));
    }
    if (r.method == "POST" && r.path == "/api/place") handle_place(fd, body);
    else if (r.method == "POST" && r.path == "/api/screenscraper") handle_account(fd, body);
    else if (r.method == "POST" && r.path == "/api/thegamesdb") handle_tgdb_key(fd, body);
    else if (r.method == "POST" && r.path == "/api/radio") handle_radio(fd, body);
    else if (r.method == "POST" && r.path == "/api/prefs") handle_prefs(fd, body);
    else if (r.method == "POST" && r.path == "/api/theme") handle_theme(fd, body);
    else if (r.method == "POST" && r.path == "/api/wallpaper") handle_wallpaper(fd, body);
    else if (r.method == "POST" && r.path == "/api/remove") handle_remove(fd, body);
    else if (r.method == "POST" && r.path == "/api/fm/rename") handle_fm_change(fd, "rename", body);
    else if (r.method == "POST" && r.path == "/api/fm/delete") handle_fm_change(fd, "delete", body);
    else if (r.method == "POST" && r.path == "/api/fm/mkdir") handle_fm_change(fd, "mkdir", body);
    else if (r.method == "POST" && r.path == "/api/art/pick") handle_art_change(fd, "pick", body);
    else if (r.method == "POST" && r.path == "/api/art/clear") handle_art_change(fd, "clear", body);
    else if (r.method == "POST" && r.path == "/api/details/remove") handle_details_remove(fd, body);
    else reply_error(fd, 404, "Not found");
}

std::string WebServer::status_json() const {
    struct statvfs vs{};
    long long free_bytes = statvfs(root_.c_str(), &vs) == 0 ? (long long)vs.f_bavail * (long long)vs.f_frsize : -1;
    std::string bios = "[";
    for (const BiosCheck& b : check_bios(root_)) {
        if (bios.size() > 1) bios += ",";
        bios += "{\"system\":" + json_str(b.system) + ",\"file\":" + json_str(b.file) +
                ",\"folder\":" + json_str(b.folder) + ",\"note\":" + json_str(b.note) +
                ",\"present\":" + (b.present ? "true" : "false") + ",\"required\":" + (b.required ? "true" : "false") +
                "}";
    }
    bios += "]";
    std::lock_guard<std::mutex> l(mu_);
    return std::string("{\"ok\":true,\"version\":\"" SPARK_VERSION "\",\"free_bytes\":") + std::to_string(free_bytes) +
           ",\"busy\":" + (busy_ ? "true" : "false") + ",\"bios\":" + bios + ",\"spark\":" + status_ + "}";
}

void WebServer::handle_upload(int fd, const Request& r, std::string& rest) {
    auto h = r.headers.find("x-spark-name");
    std::string name = safe_name(url_decode(h == r.headers.end() ? "" : h->second));
    if (name.empty() || r.length <= 0) {
        reply_error(fd, 400, "No file name or file is empty");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    struct statvfs vs{};
    if (statvfs(root_.c_str(), &vs) == 0 &&
        (long long)vs.f_bavail * (long long)vs.f_frsize < r.length + 16LL * 1024 * 1024) {
        reply_error(fd, 507, "Not enough space on the SD card");
        return;
    }
    mkdirs(upload_dir_);
    std::string token;
    {
        std::lock_guard<std::mutex> l(mu_);
        token = std::to_string(next_token_++);
    }
    std::string tmp = upload_dir_ + "/" + token + ".part";
    int out = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (out < 0) {
        reply_error(fd, 500, "Can't write to the SD card");
        return;
    }
    long long got = 0;
    bool ok = true;
    int tid;
    {
        std::lock_guard<std::mutex> l(mu_);
        tid = next_transfer_++;
        transfers_[tid] = Transfer{name, 0, r.length, now_ms()};
    }
    struct Done {
        WebServer* w;
        int id;
        ~Done() {
            std::lock_guard<std::mutex> l(w->mu_);
            w->transfers_.erase(id);
        }
    } done_guard{this, tid};
    auto write_all = [&](const char* p, size_t n) {
        while (n) {
            ssize_t w = write(out, p, n);
            if (w <= 0) return false;
            p += w;
            n -= size_t(w);
        }
        return true;
    };
    if (!rest.empty()) {
        size_t n = size_t(std::min<long long>((long long)rest.size(), r.length));
        ok = write_all(rest.data(), n);
        got = (long long)n;
    }
    std::vector<char> buf(256 * 1024);
    while (ok && got < r.length && !stop_) {
        ssize_t n = recv(fd, buf.data(), size_t(std::min<long long>((long long)buf.size(), r.length - got)), 0);
        if (n <= 0) {
            ok = false;
            break;
        }
        ok = write_all(buf.data(), size_t(n));
        got += n;
        std::lock_guard<std::mutex> l(mu_);
        transfers_[tid].done = got;
    }
    fsync(out);
    close(out);
    if (!ok || got != r.length) {
        std::remove(tmp.c_str());
        std::fprintf(stderr, "spark: upload of %s cut off (%lld of %lld bytes)\n", name.c_str(), got, r.length);
        if (got == r.length) reply_error(fd, 500, "Couldn't save it on the SD card");
        return;
    }

    Placement p = place_upload(root_, tmp, name);
    if (p.folder.empty()) {
        {
            std::lock_guard<std::mutex> l(mu_);
            pending_[token] = name;
        }
        std::string opts = "[";
        for (auto& o : p.options) {
            if (opts.size() > 1) opts += ",";
            opts += "{\"id\":" + json_str(o.first) + ",\"label\":" + json_str(o.second) + "}";
        }
        opts += "]";
        reply(fd, 200, "{\"ok\":true,\"ask\":true,\"token\":" + json_str(token) + ",\"options\":" + opts + "}");
        return;
    }
    std::string dir = root_ + "/" + p.folder;
    mkdirs(dir);
    std::string dest = dir + "/" + p.name;
    bool replaced = exists(dest);
    if (std::rename(tmp.c_str(), dest.c_str()) != 0) {
        std::remove(tmp.c_str());
        reply_error(fd, 500, "Couldn't move it into " + p.folder);
        return;
    }
    std::fprintf(stderr, "spark: upload: %s -> %s\n", name.c_str(), (p.folder + "/" + p.name).c_str());
    {
        std::lock_guard<std::mutex> l(mu_);
        last_added_ = p.name;
    }
    ++added_;
    library_changed_ = true;
    reply(fd, 200, "{\"ok\":true,\"placed\":" + json_str(p.folder + "/" + p.name) + ",\"label\":" + json_str(p.label) +
                       ",\"replaced\":" + (replaced ? "true" : "false") + "}");
}

void WebServer::handle_place(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string token = j["token"].text(), option = j["system"].text(), name;
    {
        std::lock_guard<std::mutex> l(mu_);
        auto it = pending_.find(token);
        if (it == pending_.end()) {
            reply_error(fd, 404, "That upload is gone. Upload the file again.");
            return;
        }
        name = it->second;
        if (option != "cancel") pending_.erase(it);
    }
    std::string tmp = upload_dir_ + "/" + token + ".part";
    if (option == "cancel") {
        std::lock_guard<std::mutex> l(mu_);
        pending_.erase(token);
        std::remove(tmp.c_str());
        reply(fd, 200, "{\"ok\":true}");
        return;
    }
    Placement p = place_as(root_, name, option);
    if (p.folder.empty()) {
        std::remove(tmp.c_str());
        reply_error(fd, 400, "Unknown system");
        return;
    }
    std::string dir = root_ + "/" + p.folder;
    mkdirs(dir);
    std::string dest = dir + "/" + p.name;
    bool replaced = exists(dest);
    if (std::rename(tmp.c_str(), dest.c_str()) != 0) {
        std::remove(tmp.c_str());
        reply_error(fd, 500, "Couldn't move it into " + p.folder);
        return;
    }
    std::fprintf(stderr, "spark: upload: %s -> %s (chosen)\n", name.c_str(), (p.folder + "/" + p.name).c_str());
    {
        std::lock_guard<std::mutex> l(mu_);
        last_added_ = p.name;
    }
    ++added_;
    library_changed_ = true;
    reply(fd, 200, "{\"ok\":true,\"placed\":" + json_str(p.folder + "/" + p.name) + ",\"label\":" + json_str(p.label) +
                       ",\"replaced\":" + (replaced ? "true" : "false") + "}");
}

// Removes one listed game (and what goes with it). Returns false with
// *error set if it couldn't; *removed gets the files deleted.
bool WebServer::remove_game(const std::string& rel, std::vector<std::string>* removed, std::string* error) {
    std::vector<std::string> files = files_of_game(root_, rel);
    std::vector<std::string> art;
    {
        // Only what Spark lists as a game can be removed.
        std::lock_guard<std::mutex> l(mu_);
        if (!games_.count(rel)) {
            *error = "Not in Spark's list (any more)";
            return false;
        }
        auto d = discs_.find(rel);  // and every disc of it
        if (d != discs_.end())
            for (const std::string& other : d->second)
                for (const std::string& f : files_of_game(root_, other))
                    if (std::find(files.begin(), files.end(), f) == files.end()) files.push_back(f);
        // A zip goes with every game in it: their pictures too.
        for (const auto& g : games_)
            for (const std::string& f : files)
                if (g.first == f || g.first.rfind(f + "/", 0) == 0) art.push_back(g.second);
    }
    for (const std::string& f : files) {
        // A Neo Geo romset can be a folder of files: empty it first.
        struct stat st;
        if (stat((root_ + "/" + f).c_str(), &st) == 0 && S_ISDIR(st.st_mode))
            remove_tree(root_ + "/" + f);  // folders inside it too
        if (std::remove((root_ + "/" + f).c_str()) != 0 && exists(root_ + "/" + f)) {
            *error = "Couldn't remove " + f;
            return false;
        }
        std::fprintf(stderr, "spark: upload page: removed %s\n", f.c_str());
        removed->push_back(f);
    }
    for (const std::string& a : art)
        if (!a.empty()) std::remove((root_ + "/" + a).c_str());
    // A game in its own folder (games/PSX/Game/...): drop the folder if it's empty now.
    for (const std::string& f : files) {  // each disc may have its own folder
        size_t slash = f.find_last_of('/');
        if (slash != std::string::npos && std::count(f.begin(), f.end(), '/') >= 3 &&
            lower(f).find(".zip/") == std::string::npos)
            rmdir((root_ + "/" + f.substr(0, slash)).c_str());
    }
    std::lock_guard<std::mutex> l(mu_);
    for (auto it = games_.begin(); it != games_.end();) {
        bool gone = false;
        for (const std::string& f : files)
            if (it->first == f || it->first.rfind(f + "/", 0) == 0) gone = true;
        it = gone ? games_.erase(it) : std::next(it);
    }
    return true;
}

// {"path": "..."} or {"paths": [...]}: every game that can be removed is;
// the answer lists the files removed and the games that failed.
void WebServer::handle_remove(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    std::vector<std::string> paths;
    if (!j["path"].text().empty()) paths.push_back(j["path"].text());
    for (const Json& p : j["paths"].items) paths.push_back(p.text());
    std::vector<std::string> removed;
    std::string failed;
    int ok = 0;
    for (const std::string& rel : paths) {
        // Already gone with its zip?
        bool done = false;
        for (const std::string& f : removed)
            if (rel.rfind(f + "/", 0) == 0) done = true;
        if (done) continue;
        std::string error;
        if (remove_game(rel, &removed, &error)) {
            ++ok;
        } else {
            if (!failed.empty()) failed += ",";
            failed += "{\"path\":" + json_str(rel) + ",\"error\":" + json_str(error) + "}";
        }
    }
    sync();
    if (ok) library_changed_ = true;
    std::string list;
    for (const std::string& f : removed) list += (list.empty() ? "" : ",") + json_str(f);
    if (!ok && paths.size() == 1) {
        reply(fd, 404, "{\"ok\":false,\"error\":\"That game isn't in Spark's list (any more).\",\"failed\":[" + failed + "]}");
        return;
    }
    reply(fd, 200, "{\"ok\":true,\"removed\":[" + list + "],\"failed\":[" + failed + "]}");
}

void WebServer::handle_account(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string user = j["user"].text(), password = j["password"].text();
    for (const std::string* s : {&user, &password})
        if (s->find_first_of("\r\n") != std::string::npos) {
            reply_error(fd, 400, "No line breaks, please");
            return;
        }
    // Keep any developer key lines; replace the account.
    std::string path = spark_dir_ + "/screenscraper.ini", keep;
    {
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line))
            if (line.rfind("devid", 0) == 0 || line.rfind("devpassword", 0) == 0) keep += line + "\n";
    }
    std::ofstream out(path, std::ios::trunc);
    out << "# ScreenScraper account, for box art the libretro collection doesn't have.\n"
           "# Set from Spark's upload page.\n"
        << "user=" << user << "\npassword=" << password << "\n" << keep;
    out.close();
    if (!out) {
        reply_error(fd, 500, "Couldn't save it on the SD card");
        return;
    }
    std::fprintf(stderr, "spark: upload page: ScreenScraper account set (%s)\n", user.empty() ? "removed" : user.c_str());
    account_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

// The user's own TheGamesDB API key (empty: use Spark's built-in one).
void WebServer::handle_tgdb_key(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string key = j["apikey"].text();
    for (char c : key)
        if (!std::isalnum(static_cast<unsigned char>(c))) {
            reply_error(fd, 400, "An API key is only letters and numbers");
            return;
        }
    std::string path = spark_dir_ + "/thegamesdb.ini";
    if (key.empty()) {
        std::remove(path.c_str());
    } else {
        std::ofstream out(path, std::ios::trunc);
        out << "# Your own TheGamesDB API key, for game details. Set from Spark's upload page.\n"
            << "apikey=" << key << "\n";
        out.close();
        if (!out) {
            reply_error(fd, 500, "Couldn't save it on the SD card");
            return;
        }
    }
    std::fprintf(stderr, "spark: upload page: TheGamesDB key %s\n", key.empty() ? "removed" : "set");
    tgdb_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

// ---- radio stations ---------------------------------------------------------

// {"action":"add","name":..,"url":..,"about":..} or {"action":"remove","url":..}
const std::vector<std::string>& WebServer::backup_files() {
    static const std::vector<std::string> files = {"settings.ini", "favorites.txt",      "recent.txt",
                                                   "activity.tsv", "controllers.ini",    "hotkeys.ini",
                                                   "radio.tsv",    "radio-favorites.txt"};
    return files;
}

// Puts a backup from GET /api/backup back. Only the backup's own files are
// written, and only after the whole backup has been read and checked.
void WebServer::handle_restore(int fd, const Request& r, const std::string& rest) {
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    if (r.length <= 0 || r.length > 8LL * 1024 * 1024) {
        reply_error(fd, 413, "That file is too big to be a Spark backup.");
        return;
    }
    std::string body = rest;
    char chunk[16384];
    while ((long long)body.size() < r.length) {
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return;
        body.append(chunk, size_t(n));
    }
    Json j;
    if (!Json::parse(body, j) || j["spark_backup"].text().empty() || j["files"].type != Json::Object) {
        reply_error(fd, 400, "That isn\xE2\x80\x99t a Spark backup. Choose a file Spark saved, named spark-backup-\xE2\x80\xA6.json.");
        return;
    }
    std::vector<std::pair<std::string, std::string>> put;
    for (const std::string& name : backup_files()) {
        const Json& v = j["files"][name];
        if (v.type == Json::String) put.push_back({name, v.str});
    }
    if (put.empty()) {
        reply_error(fd, 400, "That backup is empty.");
        return;
    }
    for (const auto& f : put) {
        std::string path = spark_dir_ + "/" + f.first, tmp = path + ".restore";
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o || !(o << f.second) || !(o.flush())) {
            reply_error(fd, 500, "Spark couldn\xE2\x80\x99t save to the SD card. Check that it isn\xE2\x80\x99t full.");
            return;
        }
        o.close();
        std::rename(tmp.c_str(), path.c_str());
    }
    std::fprintf(stderr, "spark: settings restored from a backup (%d files, made by Spark %s)\n", int(put.size()),
                 j["version"].text().c_str());
    restored_ = true;
    reply(fd, 200, "{\"ok\":true,\"files\":" + std::to_string(put.size()) + "}");
}

// The theme maker: {"name", "bg", "panel", "accent", "text" (#RRGGBB), "use"},
// or {"remove": true}.
// ---- wallpapers ----------------------------------------------------------------
// spark/wallpapers/<id>.png, 640x480, already sized by the page; spark/wallpapers.ini
// holds id=percent (how much of the picture shows).

std::map<std::string, int> WebServer::read_wallpapers() const {
    std::map<std::string, int> w;
    std::ifstream in(spark_dir_ + "/wallpapers.ini");
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos || !wall_id_ok(line.substr(0, eq))) continue;
        w[line.substr(0, eq)] = std::max(5, std::min(100, std::atoi(line.c_str() + eq + 1)));
    }
    return w;
}

bool WebServer::write_wallpapers(const std::map<std::string, int>& w) const {
    std::string path = spark_dir_ + "/wallpapers.ini";
    std::ofstream o(path + ".new", std::ios::trunc);
    for (const auto& e : w) o << e.first << "=" << e.second << "\n";
    if (!o.flush()) return false;
    o.close();
    return std::rename((path + ".new").c_str(), path.c_str()) == 0;
}

// The picture itself: a PNG the page made at 640x480. Headers: X-Spark-Wall (id), X-Spark-Show (percent).
void WebServer::handle_wallpaper_image(int fd, const Request& r, const std::string& rest) {
    auto h = r.headers.find("x-spark-wall");
    std::string id = h == r.headers.end() ? "" : h->second;
    if (!wall_id_ok(id)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    if (r.length <= 0 || r.length > 4LL * 1024 * 1024) {
        reply_error(fd, 413, "That picture is too big. Try a smaller one.");
        return;
    }
    std::string body = rest;
    char chunk[16384];
    while ((long long)body.size() < r.length) {
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return;
        body.append(chunk, size_t(n));
    }
    int w = 0, hgt = 0, n = 0;
    if (body.size() < 8 || body.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0 ||
        !stbi_info_from_memory(reinterpret_cast<const unsigned char*>(body.data()), int(body.size()), &w, &hgt, &n) ||
        w != 640 || hgt != 480) {
        reply_error(fd, 400, "Spark needs a 640 \xC3\x97 480 PNG. The upload page makes one for you: try again from there.");
        return;
    }
    std::string dir = spark_dir_ + "/wallpapers";
    mkdir(dir.c_str(), 0755);
    std::string path = dir + "/" + id + ".png";
    std::ofstream o(path + ".new", std::ios::binary | std::ios::trunc);
    if (!o || !(o << body) || !o.flush()) {
        reply_error(fd, 500, "Spark couldn\xE2\x80\x99t save to the SD card. Check that it isn\xE2\x80\x99t full.");
        return;
    }
    o.close();
    std::rename((path + ".new").c_str(), path.c_str());
    auto s = r.headers.find("x-spark-show");
    std::map<std::string, int> all = read_wallpapers();
    all[id] = std::max(5, std::min(100, s == r.headers.end() ? 40 : std::atoi(s->second.c_str())));
    write_wallpapers(all);
    wall_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

// {"id": id, "show": percent} or {"id": id, "remove": true}.
void WebServer::handle_wallpaper(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j) || !wall_id_ok(j["id"].text())) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string id = j["id"].text();
    std::map<std::string, int> all = read_wallpapers();
    if (j["remove"].text() == "true") {
        all.erase(id);
        std::remove((spark_dir_ + "/wallpapers/" + id + ".png").c_str());
    } else {
        if (!all.count(id)) {
            reply_error(fd, 404, "There\xE2\x80\x99s no picture there yet.");
            return;
        }
        all[id] = std::max(5, std::min(100, std::atoi(j["show"].text().c_str())));
    }
    if (!write_wallpapers(all)) {
        reply_error(fd, 500, "Spark couldn\xE2\x80\x99t save to the SD card. Check that it isn\xE2\x80\x99t full.");
        return;
    }
    wall_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

void WebServer::handle_theme(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string path = spark_dir_ + "/theme.ini";
    if (j["remove"].text() == "true") {
        std::remove(path.c_str());
        theme_cmd_ = 3;
        reply(fd, 200, "{\"ok\":true}");
        return;
    }
    std::string out;
    std::string name = j["name"].text();
    for (char& c : name)
        if (c == '\n' || c == '\r' || c == '=') c = ' ';
    if (name.size() > 24) name.resize(24);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    out += "name=" + (name.empty() ? std::string("My theme") : name) + "\n";
    for (const char* k : {"bg", "panel", "accent", "text"}) {
        std::string v = j[k].text();
        if (v.size() != 7 || v[0] != '#' || v.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) {
            reply_error(fd, 400, "Colors are written like #FFB547.");
            return;
        }
        out += std::string(k) + "=" + v + "\n";
    }
    std::ofstream o(path + ".new", std::ios::trunc);
    if (!(o << out)) {
        reply_error(fd, 500, "Spark couldn\xE2\x80\x99t save to the SD card. Check that it isn\xE2\x80\x99t full.");
        return;
    }
    o.close();
    std::rename((path + ".new").c_str(), path.c_str());
    theme_cmd_ = j["use"].text() == "true" ? 2 : 1;
    reply(fd, 200, "{\"ok\":true}");
}

// {"source": key, "on": bool} or {"system": id, "hidden": bool}.
void WebServer::handle_prefs(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    PrefCmd c;
    if (!j["source"].text().empty()) {
        c.key = j["source"].text();
        c.on = j["on"].text() == "true";
    } else if (!j["system"].text().empty()) {
        c.key = j["system"].text();
        c.is_system = true;
        c.on = j["hidden"].text() == "true";
    } else {
        reply_error(fd, 400, "Bad request");
        return;
    }
    if (c.key.size() > 40) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        if (pref_cmds_.size() < 64) pref_cmds_.push_back(c);
    }
    reply(fd, 200, "{\"ok\":true}");
}

void WebServer::handle_radio(int fd, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    auto clean = [](std::string s) {
        for (char& c : s)
            if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        while (!s.empty() && s.back() == ' ') s.pop_back();
        while (!s.empty() && s[0] == ' ') s.erase(0, 1);
        return s;
    };
    std::string action = j["action"].text(), url = clean(j["url"].text());
    if (action == "play" || action == "stop" || action == "next" || action == "prev" || action == "favorite" ||
        action == "volume") {
        if (busy_ && action != "volume" && action != "favorite") {
            reply_error(fd, 503, "A game is running. The radio comes back when you quit it.");
            return;
        }
        RadioCmd c;
        c.action = action;
        c.url = url;
        c.value = std::atoi(j["value"].text().c_str());
        {
            std::lock_guard<std::mutex> l(mu_);
            if (radio_cmds_.size() < 32) radio_cmds_.push_back(c);
        }
        reply(fd, 200, "{\"ok\":true}");
        return;
    }
    std::vector<Station> own = Radio::load_own(spark_dir_);
    if (action == "add") {
        std::string name = clean(j["name"].text()), about = clean(j["about"].text());
        if (name.empty()) {
            reply_error(fd, 400, "Give the station a name");
            return;
        }
        if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
            reply_error(fd, 400, "The address starts with http:// or https://");
            return;
        }
        if (name.size() > 60 || url.size() > 500 || about.size() > 80) {
            reply_error(fd, 400, "That\xE2\x80\x99s too long");
            return;
        }
        for (const Station& s : Radio::builtin())
            if (s.url == url) {
                reply_error(fd, 400, "Spark already has that station");
                return;
            }
        for (const Station& s : own)
            if (s.url == url) {
                reply_error(fd, 400, "You already added that station");
                return;
            }
        Station s;
        s.name = name;
        s.url = url;
        s.about = about;
        own.push_back(s);
    } else if (action == "remove") {
        size_t before = own.size();
        own.erase(std::remove_if(own.begin(), own.end(), [&](const Station& s) { return s.url == url; }), own.end());
        if (own.size() == before) {
            reply_error(fd, 404, "No such station");
            return;
        }
    } else {
        reply_error(fd, 400, "Bad request");
        return;
    }
    if (!Radio::save_own(spark_dir_, own)) {
        reply_error(fd, 500, "Couldn't save it on the SD card");
        return;
    }
    std::fprintf(stderr, "spark: upload page: radio station %s\n", action == "add" ? "added" : "removed");
    radio_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

// ---- network activity -------------------------------------------------------

void WebServer::sample_net() {
    long long now = now_ms();
    {
        std::lock_guard<std::mutex> l(mu_);
        if (now - net_at_ms_ < 1000) return;
    }
    std::ifstream f("/proc/net/dev");
    std::string line, iface;
    long long rx = 0, tx = 0, best = -1;
    while (std::getline(f, line)) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon);
        name.erase(0, name.find_first_not_of(' '));
        if (name == "lo") continue;
        std::istringstream in(line.substr(colon + 1));
        long long v[16] = {};
        for (long long& x : v) in >> x;
        rx += v[0];
        tx += v[8];
        if (v[0] + v[8] > best) {
            best = v[0] + v[8];
            iface = name;
        }
    }
    std::lock_guard<std::mutex> l(mu_);
    if (net_rx_ >= 0 && now > net_at_ms_) {
        double s = (now - net_at_ms_) / 1000.0;
        net_history_.push_back({std::max(0.0, (rx - net_rx_) / s), std::max(0.0, (tx - net_tx_) / s)});
        while (net_history_.size() > 60) net_history_.pop_front();
    }
    net_rx_ = rx;
    net_tx_ = tx;
    net_at_ms_ = now;
    net_iface_ = iface;
}

std::string WebServer::net_json() const {
    std::lock_guard<std::mutex> l(mu_);
    char b[64];
    std::string hist = "[";
    for (const Rate& r : net_history_) {
        std::snprintf(b, sizeof b, "%s[%.0f,%.0f]", hist.size() > 1 ? "," : "", r.rx, r.tx);
        hist += b;
    }
    hist += "]";
    std::string up = "[";
    long long now = now_ms();
    for (const auto& t : transfers_) {
        double secs = std::max(0.001, (now - t.second.start_ms) / 1000.0);
        std::snprintf(b, sizeof b, "%.0f", t.second.done / secs);
        if (up.size() > 1) up += ",";
        up += "{\"name\":" + json_str(t.second.name) + ",\"done\":" + std::to_string(t.second.done) +
              ",\"total\":" + std::to_string(t.second.total) + ",\"bps\":" + b + "}";
    }
    up += "]";
    Rate last = net_history_.empty() ? Rate{} : net_history_.back();
    std::snprintf(b, sizeof b, "\"rx\":%.0f,\"tx\":%.0f", last.rx, last.tx);
    return std::string("{\"ok\":true,") + b + ",\"iface\":" + json_str(net_iface_) + ",\"history\":" + hist +
           ",\"uploads\":" + up + ",\"busy\":" + (busy_ ? "true" : "false") + ",\"spark\":" + status_ + "}";
}

// Speed test, MiSTer -> this device: `bytes` of zeros as fast as they go.
void WebServer::handle_speed_down(int fd, long long bytes) {
    bytes = std::max(1LL, std::min(bytes, 64LL * 1024 * 1024));
    std::string h = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                    std::to_string(bytes) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    send_all(fd, h);
    std::vector<char> zero(64 * 1024, 0);
    while (bytes > 0 && !stop_) {
        size_t n = size_t(std::min<long long>(bytes, (long long)zero.size()));
        ssize_t w = send(fd, zero.data(), n, MSG_NOSIGNAL);
        if (w <= 0) return;
        bytes -= w;
    }
}

// Speed test, this device -> MiSTer: read and throw away.
void WebServer::handle_speed_up(int fd, const Request& r, std::string& rest) {
    if (r.length <= 0 || r.length > 64LL * 1024 * 1024) {
        reply_error(fd, 400, "Bad size");
        return;
    }
    long long start = now_ms(), got = (long long)rest.size();
    std::vector<char> buf(64 * 1024);
    while (got < r.length) {
        ssize_t n = recv(fd, buf.data(), buf.size(), 0);
        if (n <= 0) return;
        got += n;
    }
    reply(fd, 200, "{\"ok\":true,\"bytes\":" + std::to_string(got) + ",\"ms\":" + std::to_string(now_ms() - start) + "}");
}

// ---- saves -------------------------------------------------------------------

void WebServer::handle_saves(int fd) {
    std::vector<SaveFile> files;
    list_tree(root_, "saves", 0, files);
    list_tree(root_, "savestates", 0, files);
    std::string out = "[";
    for (const SaveFile& f : files) {
        if (out.size() > 1) out += ",";
        out += "{\"path\":" + json_str(f.rel) + ",\"size\":" + std::to_string(f.size) +
               ",\"time\":" + std::to_string(f.mtime) + "}";
    }
    reply(fd, 200, "{\"ok\":true,\"files\":" + out + "]}");
}

namespace {
const char* const kFmTops[] = {"games", "saves", "savestates"};

}  // namespace

// A path in the file manager: games/..., saves/... or savestates/..., with no
// "..", and not leaving those folders through a link. "" for the top.
std::string WebServer::fm_resolve(const std::string& rel_in, std::string& error) const {
    std::string rel = rel_in;
    while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);
    while (!rel.empty() && rel.back() == '/') rel.pop_back();
    std::vector<std::string> parts;
    for (size_t a = 0; a <= rel.size() && !rel.empty();) {
        size_t b = rel.find('/', a);
        if (b == std::string::npos) b = rel.size();
        std::string p = rel.substr(a, b - a);
        if (p.empty() || p == "." || p == ".." || p.find('\\') != std::string::npos) {
            error = "That isn't a folder Spark can open.";
            return "";
        }
        for (unsigned char c : p)
            if (c < 0x20) {
                error = "That isn't a folder Spark can open.";
                return "";
            }
        parts.push_back(p);
        a = b + 1;
    }
    if (parts.empty()) return root_;
    bool top_ok = false;
    for (const char* t : kFmTops) top_ok |= parts[0] == t;
    if (!top_ok) {
        error = "Only the games, saves and savestates folders can be opened here.";
        return "";
    }
    std::string path = root_ + "/" + rel;
    // The nearest part that exists must really be inside its top folder.
    char top_real[PATH_MAX], real[PATH_MAX];
    std::string probe = path;
    while (true) {
        if (realpath(probe.c_str(), real)) break;
        size_t s = probe.rfind('/');
        if (s == std::string::npos || probe.size() <= root_.size()) {
            error = "That folder isn't on the SD card.";
            return "";
        }
        probe.resize(s);
    }
    if (!realpath((root_ + "/" + parts[0]).c_str(), top_real)) {
        error = "That folder isn't on the SD card.";
        return "";
    }
    std::string r = real, t = top_real;
    if (r != t && r.compare(0, t.size() + 1, t + "/") != 0) {
        error = "That folder points somewhere Spark won't open.";
        return "";
    }
    return path;
}

void WebServer::handle_fm_list(int fd, const std::string& rel) {
    std::string error, path = fm_resolve(rel, error);
    if (path.empty()) {
        reply_error(fd, 400, error);
        return;
    }
    struct Entry {
        std::string name;
        bool dir;
        long long size, mtime;
    };
    std::vector<Entry> list;
    bool top = path == root_;
    if (top) {
        for (const char* t : kFmTops) {
            struct stat st{};
            if (stat((root_ + "/" + t).c_str(), &st) == 0 && S_ISDIR(st.st_mode))
                list.push_back({t, true, 0, (long long)st.st_mtime});
        }
    } else {
        DIR* d = opendir(path.c_str());
        if (!d) {
            reply_error(fd, 404, "That folder isn\xE2\x80\x99t there.");
            return;
        }
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n == "." || n == ".." || (n.size() > 11 && n.compare(n.size() - 11, 11, ".spark-part") == 0)) continue;
            struct stat st{};
            if (stat((path + "/" + n).c_str(), &st) != 0) continue;
            list.push_back({n, S_ISDIR(st.st_mode), S_ISDIR(st.st_mode) ? 0 : (long long)st.st_size, (long long)st.st_mtime});
            if (list.size() >= 5000) break;
        }
        closedir(d);
    }
    std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) {
        if (a.dir != b.dir) return a.dir;
        return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    std::string j = "{\"ok\":true,\"path\":" + json_str(top ? "" : path.substr(root_.size() + 1)) + ",\"entries\":[";
    for (size_t i = 0; i < list.size(); ++i)
        j += std::string(i ? "," : "") + "{\"name\":" + json_str(list[i].name) + ",\"dir\":" +
             (list[i].dir ? "true" : "false") + ",\"size\":" + std::to_string(list[i].size) +
             ",\"mtime\":" + std::to_string(list[i].mtime) + "}";
    reply(fd, 200, j + "]}");
}

void WebServer::handle_fm_download(int fd, const std::string& rel) {
    std::string error, path = fm_resolve(rel, error);
    struct stat st{};
    if (path.empty() || path == root_ || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        reply_error(fd, 404, error.empty() ? "That file isn\xE2\x80\x99t there." : error);
        return;
    }
    send_file(fd, path, st.st_size);
}

void WebServer::handle_fm_upload(int fd, const Request& r, std::string& rest) {
    auto hp = r.headers.find("x-spark-path"), hn = r.headers.find("x-spark-name"),
         hr = r.headers.find("x-spark-replace");
    std::string folder_rel = url_decode(hp == r.headers.end() ? "" : hp->second);
    std::string name = safe_name(url_decode(hn == r.headers.end() ? "" : hn->second));
    bool replace = hr != r.headers.end() && hr->second == "1";
    std::string error, folder = fm_resolve(folder_rel, error);
    if (folder.empty() || folder == root_) {
        reply_error(fd, 400, error.empty() ? "Open a folder first, then upload into it." : error);
        return;
    }
    if (name.empty() || r.length < 0) {
        reply_error(fd, 400, "No file name");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    struct stat st{};
    if (stat(folder.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        reply_error(fd, 404, "That folder isn\xE2\x80\x99t there.");
        return;
    }
    std::string dest = folder + "/" + name;
    if (stat(dest.c_str(), &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            reply_error(fd, 409, "There\xE2\x80\x99s already a folder called " + name + " here.");
            return;
        }
        if (!replace) {
            reply(fd, 409, "{\"ok\":false,\"exists\":true,\"error\":" + json_str(name + " is already here.") + "}");
            return;
        }
    }
    struct statvfs vs{};
    if (statvfs(root_.c_str(), &vs) == 0 &&
        (long long)vs.f_bavail * (long long)vs.f_frsize < r.length + 16LL * 1024 * 1024) {
        reply_error(fd, 507, "Not enough space on the SD card");
        return;
    }
    std::string tmp = dest + ".spark-part";
    int out = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (out < 0) {
        reply_error(fd, 500, "Can\xE2\x80\x99t write to the SD card");
        return;
    }
    int tid;
    {
        std::lock_guard<std::mutex> l(mu_);
        tid = next_transfer_++;
        transfers_[tid] = Transfer{name, 0, r.length, now_ms()};
    }
    struct Done {
        WebServer* w;
        int id;
        ~Done() {
            std::lock_guard<std::mutex> l(w->mu_);
            w->transfers_.erase(id);
        }
    } done_guard{this, tid};
    auto write_all = [&](const char* p, size_t n) {
        while (n) {
            ssize_t w = write(out, p, n);
            if (w <= 0) return false;
            p += w;
            n -= size_t(w);
        }
        return true;
    };
    long long got = 0;
    bool ok = true;
    if (!rest.empty()) {
        size_t n = size_t(std::min<long long>((long long)rest.size(), r.length));
        ok = write_all(rest.data(), n);
        got = (long long)n;
    }
    std::vector<char> buf(256 * 1024);
    while (ok && got < r.length && !stop_) {
        ssize_t n = recv(fd, buf.data(), size_t(std::min<long long>((long long)buf.size(), r.length - got)), 0);
        if (n <= 0) {
            ok = false;
            break;
        }
        ok = write_all(buf.data(), size_t(n));
        got += n;
        std::lock_guard<std::mutex> l(mu_);
        transfers_[tid].done = got;
    }
    fsync(out);
    close(out);
    if (!ok || got != r.length || std::rename(tmp.c_str(), dest.c_str()) != 0) {
        std::remove(tmp.c_str());
        std::fprintf(stderr, "spark: file manager: upload of %s cut off (%lld of %lld bytes)\n", name.c_str(), got, r.length);
        if (got == r.length) reply_error(fd, 500, "Couldn\xE2\x80\x99t save it on the SD card");
        return;
    }
    std::string rel = dest.substr(root_.size() + 1);
    std::fprintf(stderr, "spark: file manager: uploaded %s\n", rel.c_str());
    if (rel.rfind("games/", 0) == 0) library_changed_ = true;
    reply(fd, 200, "{\"ok\":true,\"path\":" + json_str(rel) + "}");
}

void WebServer::handle_fm_change(int fd, const std::string& what, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    std::string error, path = fm_resolve(j["path"].text(), error);
    if (path.empty()) {
        reply_error(fd, 400, error);
        return;
    }
    std::string rel = path == root_ ? "" : path.substr(root_.size() + 1);
    bool top_level = rel.find('/') == std::string::npos;  // games, saves, savestates themselves
    struct stat st{};
    if (what == "mkdir") {
        std::string name = safe_name(j["name"].text());
        if (rel.empty() || name.empty()) {
            reply_error(fd, 400, "Give the new folder a name.");
            return;
        }
        std::string dir = path + "/" + name;
        if (stat(dir.c_str(), &st) == 0) {
            reply_error(fd, 409, name + " is already here.");
            return;
        }
        if (mkdir(dir.c_str(), 0755) != 0) {
            reply_error(fd, 500, "Couldn\xE2\x80\x99t make the folder.");
            return;
        }
        std::fprintf(stderr, "spark: file manager: new folder %s/%s\n", rel.c_str(), name.c_str());
        reply(fd, 200, "{\"ok\":true}");
        return;
    }
    if (rel.empty() || top_level) {
        reply_error(fd, 400, "The games, saves and savestates folders themselves can\xE2\x80\x99t be changed.");
        return;
    }
    if (lstat(path.c_str(), &st) != 0) {
        reply_error(fd, 404, "That isn\xE2\x80\x99t there any more.");
        return;
    }
    if (what == "rename") {
        std::string name = safe_name(j["name"].text());
        if (name.empty()) {
            reply_error(fd, 400, "Give it a name.");
            return;
        }
        std::string to = path.substr(0, path.rfind('/') + 1) + name;
        struct stat st2{};
        if (to != path && stat(to.c_str(), &st2) == 0 && strcasecmp(to.c_str(), path.c_str()) != 0) {
            reply_error(fd, 409, name + " is already here.");
            return;
        }
        if (std::rename(path.c_str(), to.c_str()) != 0) {
            reply_error(fd, 500, "Couldn\xE2\x80\x99t rename it.");
            return;
        }
        std::fprintf(stderr, "spark: file manager: renamed %s to %s\n", rel.c_str(), name.c_str());
    } else if (what == "delete") {
        if (!remove_tree(path)) {
            reply_error(fd, 500, "Couldn\xE2\x80\x99t delete all of it.");
            return;
        }
        std::fprintf(stderr, "spark: file manager: deleted %s\n", rel.c_str());
    } else {
        reply_error(fd, 404, "Not found");
        return;
    }
    sync();
    if (rel.rfind("games/", 0) == 0) library_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

void WebServer::send_file(int fd, const std::string& path, long long size) {
    int in = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        reply_error(fd, 500, "Can't read it");
        return;
    }
    std::string name = path.substr(path.find_last_of('/') + 1), ascii;
    for (char ch : name) ascii += (ch == '"' || (unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) ? '_' : ch;
    send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " + std::to_string(size) +
                     "\r\nContent-Disposition: attachment; filename=\"" + ascii +
                     "\"\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    std::vector<char> buf(64 * 1024);
    ssize_t n;
    while ((n = read(in, buf.data(), buf.size())) > 0) send_all(fd, std::string(buf.data(), size_t(n)));
    close(in);
}

void WebServer::handle_file(int fd, const std::string& rel) {
    std::string path = root_ + "/" + rel;
    struct stat st{};
    if (!is_save_path(rel) || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        reply_error(fd, 404, "Not found");
        return;
    }
    int in = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        reply_error(fd, 500, "Can't read it");
        return;
    }
    std::string name = rel.substr(rel.find_last_of('/') + 1), ascii;
    for (char ch : name) ascii += (ch == '"' || (unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) ? '_' : ch;
    std::string h = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                    std::to_string(st.st_size) + "\r\nContent-Disposition: attachment; filename=\"" + ascii +
                    "\"\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    send_all(fd, h);
    std::vector<char> buf(64 * 1024);
    ssize_t n;
    while ((n = read(in, buf.data(), buf.size())) > 0) send_all(fd, std::string(buf.data(), size_t(n)));
    close(in);
}

// A zip (stored, not compressed: saves are small, and the MiSTer's CPU is slow).
void WebServer::handle_saves_zip(int fd, const std::string& kind, const std::string& folder) {
    std::vector<SaveFile> files;
    if (kind != "savestates") list_tree(root_, "saves", 0, files);
    if (kind != "saves") list_tree(root_, "savestates", 0, files);
    if (!folder.empty()) {
        std::vector<SaveFile> keep;
        for (const SaveFile& f : files) {
            size_t a = f.rel.find('/'), b = f.rel.find('/', a + 1);
            if (b != std::string::npos && f.rel.substr(a + 1, b - a - 1) == folder) keep.push_back(f);
        }
        files.swap(keep);
    }
    if (files.empty()) {
        reply_error(fd, 404, "No saves there yet");
        return;
    }
    std::string zipname = "mister-" + (kind.empty() ? std::string("saves") : kind) + (folder.empty() ? "" : "-" + folder) + ".zip";
    for (char& ch : zipname)
        if (ch == '"' || (unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E || ch == '/') ch = '_';
    send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Disposition: attachment; filename=\"" +
                     zipname + "\"\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    std::string central;
    uint32_t offset = 0;
    int count = 0;
    for (const SaveFile& f : files) {
        std::ifstream in(root_ + "/" + f.rel, std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!in.eof() && !in) continue;
        uint32_t crc = crc32_update(0, reinterpret_cast<const unsigned char*>(data.data()), data.size());
        time_t t = time_t(f.mtime);
        struct tm tmv{};
        localtime_r(&t, &tmv);
        unsigned dtime = unsigned(tmv.tm_hour << 11 | tmv.tm_min << 5 | tmv.tm_sec / 2);
        unsigned ddate = unsigned(std::max(0, tmv.tm_year - 80) << 9 | (tmv.tm_mon + 1) << 5 | tmv.tm_mday);
        std::string local;
        put32(local, 0x04034b50);
        put16(local, 10);
        put16(local, 0x0800);  // UTF-8 names
        put16(local, 0);       // stored
        put16(local, dtime);
        put16(local, ddate);
        put32(local, crc);
        put32(local, uint32_t(data.size()));
        put32(local, uint32_t(data.size()));
        put16(local, unsigned(f.rel.size()));
        put16(local, 0);
        local += f.rel;
        put32(central, 0x02014b50);
        put16(central, 20);
        put16(central, 10);
        put16(central, 0x0800);
        put16(central, 0);
        put16(central, dtime);
        put16(central, ddate);
        put32(central, crc);
        put32(central, uint32_t(data.size()));
        put32(central, uint32_t(data.size()));
        put16(central, unsigned(f.rel.size()));
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        central += f.rel;
        send_all(fd, local);
        send_all(fd, data);
        offset += uint32_t(local.size() + data.size());
        ++count;
    }
    std::string end;
    put32(end, 0x06054b50);
    put16(end, 0);
    put16(end, 0);
    put16(end, unsigned(count));
    put16(end, unsigned(count));
    put32(end, uint32_t(central.size()));
    put32(end, offset);
    put16(end, 0);
    send_all(fd, central + end);
}

// ---- pictures for the games grid --------------------------------------------

void WebServer::send_bytes(int fd, const std::string& type, const std::string& body, int max_age) {
    send_all(fd, "HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) +
                     "\r\nCache-Control: private, max-age=" + std::to_string(max_age) + "\r\nConnection: close\r\n\r\n");
    send_all(fd, body);
}

// A game's box art, if Spark has downloaded it. Only games in Spark's list.
void WebServer::handle_art(int fd, const std::string& game) {
    std::string art;
    {
        std::lock_guard<std::mutex> l(mu_);
        auto it = games_.find(game);
        if (it != games_.end()) art = it->second;
    }
    struct stat st{};
    std::string path = root_ + "/" + art;
    if (art.empty() || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        st.st_size > 8 * 1024 * 1024) {
        reply_error(fd, 404, "No picture yet");
        return;
    }
    std::ifstream in(path, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    send_bytes(fd, "image/png", data, 600);
}

void WebServer::handle_console(int fd, const std::string& id) {
    const unsigned char* data = nullptr;
    size_t size = 0;
    if (!console_png(id, &data, &size)) {
        reply_error(fd, 404, "No picture");
        return;
    }
    send_bytes(fd, "image/png", std::string(reinterpret_cast<const char*>(data), size), 86400);
}

// ---- box art finder ------------------------------------------------------------

bool WebServer::game_system(const std::string& game, std::string* system_id, std::string* error) {
    std::lock_guard<std::mutex> l(mu_);
    auto it = game_systems_.find(game);
    if (it == game_systems_.end() || !art_) {
        *error = "That game isn\xE2\x80\x99t in Spark\xE2\x80\x99s list.";
        return false;
    }
    *system_id = it->second;
    return true;
}

void WebServer::handle_art_suggest(int fd, const std::string& game, const std::string& query) {
    std::string sid, err;
    if (!game_system(game, &sid, &err)) {
        reply_error(fd, 404, err);
        return;
    }
    if (!BoxArt::libretro_system(sid)) {
        reply_error(fd, 404, "The collection has no box art for this system.");
        return;
    }
    std::string q = query.substr(0, 100);
    auto res = art_->suggest(sid, game, q, 24, &err);
    if (res.empty() && !err.empty()) {
        reply_error(fd, 502, err);
        return;
    }
    std::string out = "{\"ok\":true,\"has\":" + std::string(art_->has_art(sid, game) ? "true" : "false") + ",\"results\":[";
    for (size_t i = 0; i < res.size(); ++i) {
        if (i) out += ",";
        out += "{\"name\":" + json_str(res[i].name) + ",\"url\":" + json_str(art_->remote_url(sid, res[i].name)) +
               ",\"same\":" + (res[i].same_title ? "true" : "false") + "}";
    }
    reply(fd, 200, out + "]}");
}

void WebServer::handle_art_change(int fd, const std::string& what, const std::string& body) {
    Json j;
    if (!Json::parse(body, j)) {
        reply_error(fd, 400, "Bad request");
        return;
    }
    std::string game = j["path"].text(), sid, err;
    if (!game_system(game, &sid, &err)) {
        reply_error(fd, 404, err);
        return;
    }
    if (what == "clear") {
        art_->clear_art(sid, game);
        reply(fd, 200, "{\"ok\":true}");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    if (!art_->pick(sid, game, j["name"].text(), &err)) {
        reply_error(fd, 502, err);
        return;
    }
    reply(fd, 200, "{\"ok\":true}");
}

void WebServer::handle_art_upload(int fd, const Request& r, std::string& rest) {
    std::string game = query_param(r.query, "path"), sid, err;
    if (!game_system(game, &sid, &err)) {
        reply_error(fd, 404, err);
        return;
    }
    if (r.length <= 0 || r.length > 8LL * 1024 * 1024) {
        reply_error(fd, 413, "Pictures up to 8 MB.");
        return;
    }
    if (busy_) {
        reply_error(fd, 503, "A game is running. Quit it, then try again.");
        return;
    }
    std::string data = rest;
    char chunk[16384];
    while ((long long)data.size() < r.length) {
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return;
        data.append(chunk, size_t(n));
    }
    data.resize(size_t(r.length));
    std::string tmp;
    {
        std::lock_guard<std::mutex> l(mu_);
        tmp = spark_dir_ + "/boxart/upload-" + std::to_string(next_token_++) + ".part";
    }
    mkdir((spark_dir_ + "/boxart").c_str(), 0755);
    {
        std::ofstream out(tmp, std::ios::binary);
        out.write(data.data(), std::streamsize(data.size()));
        if (!out) {
            reply_error(fd, 500, "Couldn\xE2\x80\x99t save it on the SD card.");
            return;
        }
    }
    bool used = art_->use_file(sid, game, tmp, &err);
    std::remove(tmp.c_str());  // use_file copies it; nothing left behind either way
    if (!used) {
        reply_error(fd, 400, err);
        return;
    }
    reply(fd, 200, "{\"ok\":true}");
}

// ---- Game details: Skraper's gamelist.xml, one per system ----

namespace {
bool known_system(const std::string& id) {
    for (const System& s : Library::systems())
        if (s.id == id) return true;
    return false;
}
}  // namespace

// For each system: whether it has a gamelist.xml here, how many games the
// file describes, and how many of yours it matches.
void WebServer::handle_details(int fd) {
    std::map<std::string, std::vector<std::string>> stems;  // system -> file stems
    std::map<std::string, std::pair<int, int>> counts;
    {
        std::lock_guard<std::mutex> l(mu_);
        counts = details_counts_;
        for (auto& kv : game_systems_) {
            std::string name = kv.first.substr(kv.first.find_last_of('/') + 1);
            size_t dot = name.find_last_of('.');
            stems[kv.second].push_back(dot == std::string::npos ? name : name.substr(0, dot));
        }
    }
    std::string out = "[";
    for (const System& s : Library::systems()) {
        std::ifstream f(spark_dir_ + "/meta/" + s.id + ".xml", std::ios::binary);
        if (!f) continue;
        std::ostringstream text;
        text << f.rdbuf();
        Metadata::Table t;
        for (auto& kv : Metadata::parse_gamelist(text.str())) t.add(kv.first, kv.second);
        int matched = 0;
        for (auto& st : stems[s.id])
            if (t.find(st)) ++matched;
        if (out.size() > 1) out += ",";
        out += "{\"id\":" + json_str(s.id) + ",\"name\":" + json_str(s.name) +
               ",\"games\":" + std::to_string(t.by_name.size()) + ",\"matched\":" + std::to_string(matched) +
               ",\"yours\":" + std::to_string(stems[s.id].size()) + "}";
    }
    // Every system with games: how many have details, from any source.
    std::string cov = "[";
    for (const System& s : Library::systems()) {
        auto c = counts.find(s.id);
        if (c == counts.end() || c->second.second == 0) continue;
        if (cov.size() > 1) cov += ",";
        cov += "{\"id\":" + json_str(s.id) + ",\"name\":" + json_str(s.name) +
               ",\"have\":" + std::to_string(c->second.first) + ",\"games\":" + std::to_string(c->second.second) + "}";
    }
    reply(fd, 200, "{\"ok\":true,\"lists\":" + out + "],\"coverage\":" + cov + "]}");
}

void WebServer::handle_details_upload(int fd, const Request& r, std::string& rest) {
    std::string sid = query_param(r.query, "system");
    if (!known_system(sid)) {
        reply_error(fd, 400, "Pick the system this list is for.");
        return;
    }
    if (r.length <= 0 || r.length > 48LL * 1024 * 1024) {
        reply_error(fd, 413, "Lists up to 48 MB.");
        return;
    }
    std::string data = rest;
    char chunk[16384];
    while ((long long)data.size() < r.length) {
        ssize_t n = recv(fd, chunk, sizeof chunk, 0);
        if (n <= 0) return;
        data.append(chunk, size_t(n));
    }
    data.resize(size_t(r.length));
    auto games = Metadata::parse_gamelist(data);
    if (games.empty()) {
        reply_error(fd, 400, "No games with details in this file. Is it a gamelist.xml from Skraper?");
        return;
    }
    std::string dir = spark_dir_ + "/meta", file = dir + "/" + sid + ".xml", tmp = file + ".part";
    mkdir(dir.c_str(), 0755);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(data.data(), std::streamsize(data.size()));
        if (!out) {
            reply_error(fd, 500, "Couldn\xE2\x80\x99t save it on the SD card.");
            return;
        }
    }
    if (std::rename(tmp.c_str(), file.c_str()) != 0) {
        reply_error(fd, 500, "Couldn\xE2\x80\x99t save it on the SD card.");
        return;
    }
    std::fprintf(stderr, "spark: web: gamelist.xml for %s (%zu games)\n", sid.c_str(), games.size());
    details_changed_ = true;
    reply(fd, 200, "{\"ok\":true,\"games\":" + std::to_string(games.size()) + "}");
}

void WebServer::handle_details_remove(int fd, const std::string& body) {
    Json j;
    std::string sid;
    if (Json::parse(body, j)) sid = j["system"].text();
    if (!known_system(sid)) {
        reply_error(fd, 400, "Unknown system.");
        return;
    }
    std::remove((spark_dir_ + "/meta/" + sid + ".xml").c_str());
    details_changed_ = true;
    reply(fd, 200, "{\"ok\":true}");
}

void WebServer::handle_art_missing(int fd) {
    std::map<std::string, std::string> games;
    {
        std::lock_guard<std::mutex> l(mu_);
        games = games_;
    }
    std::string out = "{\"ok\":true,\"paths\":[";
    bool first = true;
    for (auto& g : games) {
        struct stat st{};
        std::string p = root_ + "/" + g.second;
        if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) continue;
        if (!first) out += ",";
        first = false;
        out += json_str(g.first);
    }
    reply(fd, 200, out + "]}");
}

}  // namespace spark
