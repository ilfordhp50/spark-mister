// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pictures of the consoles (assets/consoles, compiled in) and a line about
// each, for the Systems screen.
#pragma once

#include <SDL.h>

#include <map>
#include <string>

namespace spark {

struct ConsoleInfo {
    const char* maker_year;  // "Nintendo · 1991"
};
const ConsoleInfo* console_info(const std::string& system_id);

class ConsolePictures {
public:
    ~ConsolePictures();
    // The system's picture (nullptr if there's none); w/h get its size.
    SDL_Texture* get(SDL_Renderer* ren, const std::string& system_id, int* w, int* h);

private:
    struct Pic { SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    std::map<std::string, Pic> cache_;
};

}  // namespace spark
