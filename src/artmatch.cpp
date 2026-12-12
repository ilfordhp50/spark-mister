// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "artmatch.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace spark::artmatch {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const char* roman(const std::string& w) {
    static const char* const r[][2] = {{"ii", "2"},  {"iii", "3"}, {"iv", "4"},  {"v", "5"},     {"vi", "6"},
                                       {"vii", "7"}, {"viii", "8"}, {"ix", "9"}, {"x", "10"},   {"xi", "11"},
                                       {"xii", "12"}, {"xiii", "13"}};
    for (auto& p : r)
        if (w == p[0]) return p[1];
    return nullptr;
}

void add_region(std::vector<std::string>& out, const std::string& tag) {
    static const char* const full[] = {"USA",   "Europe", "Japan", "World",  "Korea", "Brazil", "Germany", "France",
                                       "Spain", "Italy",  "Asia",  "Australia", "Canada", "China", "Netherlands",
                                       "Sweden"};
    for (const char* r : full)
        if (tag == r) {
            out.push_back(tag);
            return;
        }
    // Older GoodTools names: (U), (E), (J), (UE), (JU)...
    if (tag.size() <= 3 && !tag.empty() && std::all_of(tag.begin(), tag.end(), [](char c) { return std::strchr("UEJW", c); })) {
        for (char c : tag)
            out.push_back(c == 'U' ? "USA" : c == 'E' ? "Europe" : c == 'J' ? "Japan" : "World");
    }
}

bool odd_tag(const std::string& tag) {
    static const char* const odd[] = {"beta", "proto", "demo", "sample", "pirate", "hack", "unl", "kiosk", "debug",
                                      "aftermarket", "homebrew", "pre-release", "promo"};
    std::string t = lower(tag);
    for (const char* o : odd)
        if (t.find(o) != std::string::npos) return true;
    return false;
}

double dice_words(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    if (a.empty() || b.empty()) return 0;
    std::vector<bool> used(b.size());
    int common = 0;
    for (const auto& w : a)
        for (size_t j = 0; j < b.size(); ++j)
            if (!used[j] && b[j] == w) {
                used[j] = true;
                ++common;
                break;
            }
    return 2.0 * common / double(a.size() + b.size());
}

double dice_grams(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.empty() || b.empty()) return 0;
    size_t i = 0, j = 0;
    int common = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            ++common;
            ++i;
            ++j;
        } else if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    return 2.0 * common / double(a.size() + b.size());
}

bool contains_all(const std::vector<std::string>& name, const std::vector<std::string>& query) {
    for (const auto& q : query) {
        bool found = false;
        for (const auto& w : name)
            if (w.compare(0, q.size(), q) == 0) {  // "zel" finds "zelda"
                found = true;
                break;
            }
        if (!found) return false;
    }
    return !query.empty();
}

struct Scored {
    size_t i;
    double score, base;
    bool same;
};

std::vector<Scored> score_all(const std::vector<Parsed>& parsed, const Parsed& want, bool query) {
    std::vector<Scored> out;
    out.reserve(parsed.size());
    for (size_t i = 0; i < parsed.size(); ++i) {
        const Parsed& p = parsed[i];
        bool same = !want.words.empty() && p.words == want.words;
        double base = same ? 1.0 : 0.6 * dice_words(want.words, p.words) + 0.4 * dice_grams(want.grams, p.grams);
        if (query && !same && contains_all(p.words, want.words)) base = std::max(base, 0.8 + 0.1 * base);
        if (base < 0.3) continue;
        double s = base;
        // The same region as the game (or USA/World when it has none) first.
        bool shared = false;
        for (const auto& r : p.regions)
            if (std::find(want.regions.begin(), want.regions.end(), r) != want.regions.end()) shared = true;
        if (shared) s += 0.04;
        else if (want.regions.empty() && std::find(p.regions.begin(), p.regions.end(), "USA") != p.regions.end()) s += 0.03;
        else if (want.regions.empty() && std::find(p.regions.begin(), p.regions.end(), "World") != p.regions.end()) s += 0.02;
        if (p.odd && !want.odd) s -= 0.06;
        out.push_back({i, s, base, same});
    }
    std::stable_sort(out.begin(), out.end(), [](const Scored& a, const Scored& b) { return a.score > b.score; });
    return out;
}

}  // namespace

Parsed parse(const std::string& name_in) {
    Parsed p;
    std::string name = name_in;
    if (name.size() > 4 && lower(name.substr(name.size() - 4)) == ".png") name.resize(name.size() - 4);
    // The title is what comes before the first (tag) or [tag].
    size_t cut = name.size();
    for (size_t i = 0; i < name.size(); ++i)
        if ((name[i] == '(' || name[i] == '[') && i > 0) {
            cut = i;
            break;
        }
    std::string title = name.substr(0, cut);
    // Tags: "(USA, Europe)" "(Rev 1)" "(Beta)"...
    for (size_t i = cut; i < name.size(); ++i) {
        if (name[i] != '(' && name[i] != '[') continue;
        size_t end = name.find(name[i] == '(' ? ')' : ']', i);
        if (end == std::string::npos) break;
        std::string tag = name.substr(i + 1, end - i - 1);
        if (odd_tag(tag)) p.odd = true;
        size_t s = 0;
        while (s <= tag.size()) {
            size_t c = tag.find(',', s);
            if (c == std::string::npos) c = tag.size();
            std::string part = tag.substr(s, c - s);
            while (!part.empty() && part.front() == ' ') part.erase(0, 1);
            while (!part.empty() && part.back() == ' ') part.pop_back();
            add_region(p.regions, part);
            s = c + 1;
        }
        i = end;
    }
    // Words: lower case; & = and; apostrophes dropped; anything else splits.
    std::string clean;
    for (size_t i = 0; i < title.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(title[i]);
        if (c == '&') clean += " and ";
        else if (c == '\'' || c == '`') continue;
        else if (std::isalnum(c) || c >= 0x80) clean += char(std::tolower(c));
        else clean += ' ';
    }
    size_t s = 0;
    while (s < clean.size()) {
        size_t e = clean.find(' ', s);
        if (e == std::string::npos) e = clean.size();
        if (e > s) {
            std::string w = clean.substr(s, e - s);
            if (const char* r = roman(w)) w = r;
            if (w != "the") p.words.push_back(w);
        }
        s = e + 1;
    }
    std::string joined;
    for (auto& w : p.words) joined += w;
    for (size_t i = 0; i + 2 < joined.size(); ++i)
        p.grams.push_back(uint32_t(uint8_t(joined[i])) << 16 | uint32_t(uint8_t(joined[i + 1])) << 8 |
                          uint8_t(joined[i + 2]));
    if (joined.size() > 0 && joined.size() < 3) p.grams.push_back(uint32_t(uint8_t(joined[0])) << 16);
    std::sort(p.grams.begin(), p.grams.end());
    p.grams.erase(std::unique(p.grams.begin(), p.grams.end()), p.grams.end());
    return p;
}

std::vector<Suggestion> suggest(const std::vector<std::string>& names, const std::vector<Parsed>& parsed,
                                const std::string& wanted, size_t n, bool query) {
    Parsed want = parse(wanted);
    std::vector<Suggestion> out;
    for (const Scored& s : score_all(parsed, want, query)) {
        if (out.size() >= n) break;
        out.push_back({names[s.i], std::min(1.0, std::max(0.0, s.score)), s.same});
    }
    return out;
}

std::string best_guess(const std::vector<std::string>& names, const std::vector<Parsed>& parsed,
                       const std::string& stem, double* score) {
    Parsed want = parse(stem);
    auto all = score_all(parsed, want, false);
    if (all.empty()) return "";
    const Scored& top = all[0];
    if (score) *score = top.base;
    if (parsed[top.i].odd && !want.odd) return "";
    if (top.same) return names[top.i];  // same title, best region
    // Otherwise only when it's very alike and nothing else comes close.
    if (top.base < 0.9) return "";
    for (size_t k = 1; k < all.size(); ++k) {
        if (parsed[all[k].i].words == parsed[top.i].words) continue;  // another region of the same game
        if (all[k].base > top.base - 0.08) return "";
        break;
    }
    return names[top.i];
}

}  // namespace spark::artmatch
