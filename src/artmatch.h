// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Box art finder: matches a game's file name (or words typed on the upload
// page) against the names in the libretro collection, for suggestions and
// for "best guess" downloads.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace spark::artmatch {

// A name taken apart once, so thousands can be compared quickly.
struct Parsed {
    std::vector<std::string> words;  // lower case, "the" dropped, II -> 2
    std::vector<uint32_t> grams;     // sorted letter triples of the title
    std::vector<std::string> regions;  // USA, Europe, Japan, World...
    bool odd = false;                // beta, prototype, demo, hack, pirate...
};
Parsed parse(const std::string& name);

struct Suggestion {
    std::string name;
    double score = 0;  // 0..1, how alike the titles are (plus a little for the region)
    bool same_title = false;  // the titles match once tidied up
};

// The n names most like `wanted`, best first. `query` = words typed by the
// player: then every name containing all of them ranks high too.
std::vector<Suggestion> suggest(const std::vector<std::string>& names, const std::vector<Parsed>& parsed,
                                const std::string& wanted, size_t n, bool query = false);

// A name sure enough to download without asking, or "" if none is.
std::string best_guess(const std::vector<std::string>& names, const std::vector<Parsed>& parsed,
                       const std::string& stem, double* score = nullptr);

}  // namespace spark::artmatch
