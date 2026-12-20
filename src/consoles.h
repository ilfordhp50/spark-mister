// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pictures of the consoles (assets/consoles, compiled in) and a line about
// each, for the Systems screen.
#pragma once

#include <SDL.h>

#include <cstdint>
#include <map>
#include <string>

namespace spark {

struct ConsoleInfo {
    const char* maker_year;  // "Nintendo · 1991"
};
const ConsoleInfo* console_info(const std::string& system_id);
// The system's picture as PNG bytes; false if there's none.
bool console_png(const std::string& system_id, const unsigned char** data, size_t* size);

class ConsolePictures {
public:
    ~ConsolePictures();
    // Line art (MinUIfied, tinted to `tint`) instead of photos. Changing it drops the cache.
    void set_lines(bool lines);
    bool lines() const { return lines_; }
    void set_tint(uint8_t r, uint8_t g, uint8_t b) { tint_r_ = r; tint_g_ = g; tint_b_ = b; }
    // The system's picture (nullptr if there's none); w/h get its size.
    SDL_Texture* get(SDL_Renderer* ren, const std::string& system_id, int* w, int* h);

private:
    struct Pic { SDL_Texture* tex = nullptr; int w = 0, h = 0; bool line = false; };
    std::map<std::string, Pic> cache_;
    bool lines_ = false;
    uint8_t tint_r_ = 255, tint_g_ = 255, tint_b_ = 255;
};

}  // namespace spark
