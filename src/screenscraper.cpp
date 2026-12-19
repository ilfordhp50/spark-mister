// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "screenscraper.h"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#ifndef SPARK_SS_DEVID
#define SPARK_SS_DEVID ""
#endif
#ifndef SPARK_SS_DEVPASSWORD
#define SPARK_SS_DEVPASSWORD ""
#endif
#ifndef SPARK_VERSION
#define SPARK_VERSION "0"
#endif

namespace spark {

// ---- JSON -------------------------------------------------------------

namespace {

const Json kNull;

struct Parser {
    const std::string& s;
    size_t i = 0;
    int depth = 0;

    void ws() {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    }
    bool lit(const char* w) {
        size_t n = std::strlen(w);
        if (s.compare(i, n, w) != 0) return false;
        i += n;
        return true;
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        } else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& v) {
        if (i + 4 > s.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out) {
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= s.size()) return false;
            char e = s[i++];
            switch (e) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && s.compare(i, 2, "\\u") == 0) {
                        i += 2;
                        unsigned lo;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: out += e;  // \" \\ \/
            }
        }
        return false;
    }
    bool value(Json& v) {
        if (++depth > 64) return false;
        ws();
        if (i >= s.size()) return false;
        bool ok = true;
        char c = s[i];
        if (c == '{') {
            v.type = Json::Object;
            ++i;
            ws();
            if (i < s.size() && s[i] == '}') {
                ++i;
            } else {
                for (;;) {
                    ws();
                    std::string key;
                    if (!string(key)) return false;
                    ws();
                    if (i >= s.size() || s[i++] != ':') return false;
                    Json item;
                    if (!value(item)) return false;
                    v.fields.emplace_back(std::move(key), std::move(item));
                    ws();
                    if (i < s.size() && s[i] == ',') {
                        ++i;
                        continue;
                    }
                    if (i < s.size() && s[i] == '}') {
                        ++i;
                        break;
                    }
                    return false;
                }
            }
        } else if (c == '[') {
            v.type = Json::Array;
            ++i;
            ws();
            if (i < s.size() && s[i] == ']') {
                ++i;
            } else {
                for (;;) {
                    Json item;
                    if (!value(item)) return false;
                    v.items.push_back(std::move(item));
                    ws();
                    if (i < s.size() && s[i] == ',') {
                        ++i;
                        continue;
                    }
                    if (i < s.size() && s[i] == ']') {
                        ++i;
                        break;
                    }
                    return false;
                }
            }
        } else if (c == '"') {
            v.type = Json::String;
            ok = string(v.str);
        } else if (lit("true")) {
            v.type = Json::Bool;
            v.str = "true";
        } else if (lit("false")) {
            v.type = Json::Bool;
            v.str = "false";
        } else if (lit("null")) {
            v.type = Json::Null;
        } else {
            size_t start = i;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || std::strchr("+-.eE", s[i]))) ++i;
            if (i == start) return false;
            v.type = Json::Number;
            v.str = s.substr(start, i - start);
        }
        --depth;
        return ok;
    }
};

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    return s.substr(a);
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string with_commas(long n) {
    std::string d = std::to_string(n), out;
    for (size_t k = 0; k < d.size(); ++k) {
        if (k && (d.size() - k) % 3 == 0) out += ',';
        out += d[k];
    }
    return out;
}

const char* kTemplate =
    "# ScreenScraper account, for box art the libretro collection doesn't have.\n"
    "# Make a free account at www.screenscraper.fr, put your username and\n"
    "# password after the = signs, save, then in Spark open\n"
    "# Settings > ScreenScraper and press A.\n"
    "user=\n"
    "password=\n";

}  // namespace

const Json& Json::operator[](const std::string& key) const {
    for (const auto& f : fields)
        if (f.first == key) return f.second;
    return kNull;
}

const Json& Json::operator[](size_t i) const { return i < items.size() ? items[i] : kNull; }

bool Json::parse(const std::string& in, Json& out) {
    Parser p{in};
    out = Json();
    if (!p.value(out)) return false;
    p.ws();
    return p.i == in.size();
}

// ---- ScreenScraper ------------------------------------------------------

ScreenScraper::ScreenScraper(std::string spark_dir) : spark_dir_(std::move(spark_dir)) {
    const char* base = std::getenv("SPARK_SS_BASE");  // tests
    base_url = base && *base ? base : "https://api.screenscraper.fr/api2";
}

void ScreenScraper::load_account() {
    std::string path = spark_dir_ + "/screenscraper.ini";
    user_.clear();
    password_.clear();
    devid_ = SPARK_SS_DEVID;
    devpassword_ = SPARK_SS_DEVPASSWORD;
    std::ifstream f(path);
    if (!f) {
        std::ofstream(path) << kTemplate;
    } else {
        std::string line;
        while (std::getline(f, line)) {
            line = trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
            if (k == "user" || k == "username") user_ = v;
            else if (k == "password") password_ = v;
            else if (k == "devid") devid_ = v;
            else if (k == "devpassword") devpassword_ = v;
        }
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        shown_user_ = user_;
    }
    if (user_.empty() || password_.empty()) set_state(State::NotSetUp, "");
    else if (devid_.empty()) set_state(State::NoDevKey, "");
    else set_state(State::Checking, "");
}

std::string ScreenScraper::query(const std::string& page) const {
    return base_url + "/" + page + "?devid=" + url_encode(devid_) + "&devpassword=" + url_encode(devpassword_) +
           "&softname=" + url_encode("Spark " SPARK_VERSION) + "&output=json&ssid=" + url_encode(user_) +
           "&sspassword=" + url_encode(password_);
}

bool ScreenScraper::worth_waiting() const {
    State s = state_;
    if (s == State::NetError || s == State::Closed) return true;
    // 429: too many at once. 430: today's lookups are used up. 431: too
    // many games it didn't know today.
    return s == State::Quota && !day_limit_ && last_http_ == 429;
}

// Keeps to the account's lookups a minute, so ScreenScraper doesn't turn
// Spark away for asking too fast.
void ScreenScraper::pace() {
    int pm = per_min_;
    if (pm <= 0) return;
    auto gap = std::chrono::milliseconds(std::min(5000, 60000 / pm + 50));
    std::chrono::steady_clock::time_point wait_until;
    {
        std::lock_guard<std::mutex> l(mu_);
        wait_until = last_req_ + gap;
        auto now = std::chrono::steady_clock::now();
        last_req_ = std::max(now, wait_until);
    }
    std::this_thread::sleep_until(wait_until);
}

void ScreenScraper::set_state(State s, const std::string& detail) {
    std::lock_guard<std::mutex> l(mu_);
    detail_ = detail;
    state_ = s;
}

std::string ScreenScraper::user() const {
    std::lock_guard<std::mutex> l(mu_);
    return shown_user_;
}

std::string ScreenScraper::detail() const {
    std::lock_guard<std::mutex> l(mu_);
    return detail_;
}

std::string ScreenScraper::hide_secrets(const std::string& url) {
    std::string out = url;
    for (const char* key : {"devpassword=", "sspassword="}) {
        size_t p = out.find(key);
        if (p == std::string::npos) continue;
        p += std::strlen(key);
        size_t e = out.find('&', p);
        out.replace(p, e == std::string::npos ? std::string::npos : e - p, "***");
    }
    return out;
}

namespace {

// What an HTTP status from ScreenScraper means for Spark.
ScreenScraper::State state_for(int http, const std::string& body) {
    using S = ScreenScraper::State;
    switch (http) {
        case 401: case 423: return S::Closed;            // closed for now (busy) / closed
        case 403: return body.find("veloppeur") != std::string::npos ? S::NoDevKey : S::BadLogin;
        case 426: return S::NoDevKey;                    // this Spark isn't accepted any more
        case 429: case 430: case 431: return S::Quota;   // too many at once / today
        default: return S::NetError;
    }
}

}  // namespace

void ScreenScraper::check_login(const Fetch& fetch, const std::string& tmp) {
    if (state_ != State::Checking) return;
    int http = 0;
    int rc = fetch(query("ssuserInfos.php"), tmp, &http);
    std::string body = read_file(tmp);
    std::remove(tmp.c_str());
    if (rc != 0) {
        std::fprintf(stderr, "spark: screenscraper: can't reach it (curl %d)\n", rc);
        last_http_ = 0;
        set_state(State::NetError, "curl " + std::to_string(rc));
        return;
    }
    Json j;
    if (http != 200 || !Json::parse(body, j)) {
        State s = http == 200 ? State::NetError : state_for(http, body);
        std::fprintf(stderr, "spark: screenscraper: login answer %d: %.120s\n", http, body.c_str());
        last_http_ = http;
        set_state(s, "HTTP " + std::to_string(http));
        return;
    }
    const Json& u = j["response"]["ssuser"];
    long today = std::atol(u["requeststoday"].text().c_str());
    long max = std::atol(u["maxrequestsperday"].text().c_str());
    std::string name = u["id"].text();
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!name.empty()) shown_user_ = name;
    }
    std::string d = max > 0 ? with_commas(std::max(0L, max - today)) + " of " + with_commas(max) + " lookups left today"
                            : "";
    std::fprintf(stderr, "spark: screenscraper: signed in as %s (%ld of %ld lookups used today)\n", user().c_str(),
                 today, max);
    per_min_ = std::atoi(u["maxrequestspermin"].text().c_str());
    day_limit_ = max > 0 && today >= max;
    if (max > 0 && today >= max) set_state(State::Quota, d);
    else set_state(State::SignedIn, d);
}

int ScreenScraper::system_number(const std::string& id) {
    static const std::map<std::string, int> ids = {
        {"Genesis", 1},  {"MasterSystem", 2}, {"NES", 3},    {"SNES", 4},     {"Gameboy", 9},
        {"GameboyColor", 10}, {"GBA", 12},    {"Atari2600", 26}, {"TurboGrafx16", 31}, {"PSX", 57},
        {"Arcade", 75},  {"NeoGeo", 142},
    };
    auto it = ids.find(id);
    return it == ids.end() ? 0 : it->second;
}

std::string ScreenScraper::rom_name(const Game& g) {
    std::string base = g.path.substr(g.path.find_last_of('/') + 1);
    if (g.ext != ".mra") return base;
    // Arcade: ScreenScraper knows MAME set names, which the .mra file holds.
    std::string mra = read_file(g.path);
    size_t a = mra.find("<setname>");
    if (a != std::string::npos) {
        size_t b = mra.find("</setname>", a);
        if (b != std::string::npos) return trim(mra.substr(a + 9, b - a - 9)) + ".zip";
    }
    a = mra.find("zip=\"");
    if (a != std::string::npos) {
        size_t b = mra.find_first_of("|\"", a + 5);
        if (b != std::string::npos) return mra.substr(a + 5, b - a - 5);
    }
    return base;
}

std::string ScreenScraper::pick_box(const Json& answer, const std::string& tags) {
    return pick_media(answer, tags, {"box-2D", "flyer"});
}

std::string ScreenScraper::pick_media(const Json& answer, const std::string& tags,
                                      std::initializer_list<const char*> types) {
    const Json& medias = answer["response"]["jeu"]["medias"];
    // Regions in the order to try: the game's own, then the usual ones.
    static const std::pair<const char*, const char*> tag_regions[] = {
        {"USA", "us"},    {"Europe", "eu"}, {"Japan", "jp"}, {"World", "wor"}, {"UK", "uk"},
        {"France", "fr"}, {"Germany", "de"}, {"Spain", "sp"}, {"Italy", "it"},  {"Korea", "kr"},
        {"Brazil", "br"}, {"Australia", "au"},
    };
    std::vector<std::string> order;
    for (const auto& tr : tag_regions)
        if (tags.find(tr.first) != std::string::npos) order.push_back(tr.second);
    for (const char* r : {"us", "wor", "eu", "ss", "jp"}) order.push_back(r);
    for (const char* type : types) {
        for (const std::string& region : order)
            for (const Json& m : medias.items)
                if (m["type"].text() == type && m["region"].text() == region && !m["url"].text().empty())
                    return m["url"].text();
        for (const Json& m : medias.items)
            if (m["type"].text() == type && !m["url"].text().empty()) return m["url"].text();
    }
    return "";
}

ScreenScraper::Find ScreenScraper::find_box(const Fetch& fetch, const std::string& tmp, const std::string& system_id,
                                            const Game& g, std::string* media_url) {
    Media m;
    Find f = lookup(fetch, tmp, system_id, g, &m);
    if (f != Find::Found) return f;
    if (m.box.empty()) return Find::NotFound;
    *media_url = m.box;
    ++found_;
    return Find::Found;
}

ScreenScraper::Find ScreenScraper::lookup(const Fetch& fetch, const std::string& tmp, const std::string& system_id,
                                          const Game& g, Media* out) {
    int sys = system_number(system_id);
    if (!usable() || !sys) return usable() ? Find::NotFound : Find::Stop;
    std::string url = query("jeuInfos.php") + "&systemeid=" + std::to_string(sys) + "&romtype=rom&romnom=" +
                      url_encode(rom_name(g));
    struct stat st{};
    if (stat(g.path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) url += "&romtaille=" + std::to_string(st.st_size);
    pace();
    int http = 0;
    int rc = fetch(url, tmp, &http);
    std::string body = read_file(tmp);
    std::remove(tmp.c_str());
    if (rc != 0) {
        std::fprintf(stderr, "spark: screenscraper: can't reach it (curl %d)\n", rc);
        last_http_ = 0;
        set_state(State::NetError, "curl " + std::to_string(rc));
        return Find::Stop;
    }
    if (http == 404) return Find::NotFound;
    Json j;
    if (http != 200 || !Json::parse(body, j)) {
        State s = http == 200 ? State::NetError : state_for(http, body);
        std::fprintf(stderr, "spark: screenscraper: answer %d for %s: %.120s\n", http, rom_name(g).c_str(),
                     body.c_str());
        if (s == State::NetError && http == 200) return Find::NotFound;  // odd answer for this one game
        last_http_ = http;
        if (http == 430) day_limit_ = true;
        set_state(s, "HTTP " + std::to_string(http));
        return Find::Stop;
    }
    const Json& u = j["response"]["ssuser"];
    long today = std::atol(u["requeststoday"].text().c_str());
    long max = std::atol(u["maxrequestsperday"].text().c_str());
    if (max > 0) {
        std::lock_guard<std::mutex> l(mu_);
        detail_ = with_commas(std::max(0L, max - today)) + " of " + with_commas(max) + " lookups left today";
    }
    if (int pm = std::atoi(u["maxrequestspermin"].text().c_str()); pm > 0) per_min_ = pm;
    auto sized = [](const std::string& u) {
        return u.empty() ? u : u + (u.find('?') == std::string::npos ? "?" : "&") + "maxwidth=400&maxheight=400";
    };
    out->box = sized(pick_box(j, g.tags));
    out->cart = sized(pick_media(j, g.tags, {"support-2D"}));
    out->label = sized(pick_media(j, g.tags, {"support-texture"}));
    return Find::Found;
}

}  // namespace spark
