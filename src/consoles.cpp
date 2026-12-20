// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "consoles.h"

#include "stb_image.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

extern const uint8_t console_Atari2600_png[];
extern const size_t console_Atari2600_png_size;
extern const uint8_t console_GBA_png[];
extern const size_t console_GBA_png_size;
extern const uint8_t console_Gameboy_png[];
extern const size_t console_Gameboy_png_size;
extern const uint8_t console_GameboyColor_png[];
extern const size_t console_GameboyColor_png_size;
extern const uint8_t console_Genesis_png[];
extern const size_t console_Genesis_png_size;
extern const uint8_t console_MasterSystem_png[];
extern const size_t console_MasterSystem_png_size;
extern const uint8_t console_NES_png[];
extern const size_t console_NES_png_size;
extern const uint8_t console_NeoGeo_png[];
extern const size_t console_NeoGeo_png_size;
extern const uint8_t console_PSX_png[];
extern const size_t console_PSX_png_size;
extern const uint8_t console_SNES_png[];
extern const size_t console_SNES_png_size;
extern const uint8_t console_TurboGrafx16_png[];
extern const size_t console_TurboGrafx16_png_size;

struct console_lines_entry { const char* name; const uint8_t* data; size_t size; };
extern const console_lines_entry console_lines[];
extern const size_t console_lines_count;

namespace spark {

namespace {
// Line art for a system or core id; some ids share a drawing.
const console_lines_entry* line_art(std::string id) {
    static const std::map<std::string, std::string> alias = {
        {"MegaDrive", "Genesis"}, {"SMS", "MasterSystem"}, {"Minimig", "Amiga"}, {"MSX1", "MSX"},
        {"PCXT", "ao486"},        {"Gameboy2P", "Gameboy"}, {"GBA2P", "GBA"},
    };
    auto a = alias.find(id);
    if (a != alias.end()) id = a->second;
    for (size_t i = 0; i < console_lines_count; ++i)
        if (id == console_lines[i].name) return &console_lines[i];
    return nullptr;
}
struct Blob { const uint8_t* data; size_t size; };
const std::map<std::string, Blob>& blobs() {
    static const std::map<std::string, Blob> m = {
        {"Atari2600", {console_Atari2600_png, console_Atari2600_png_size}},
        {"GBA", {console_GBA_png, console_GBA_png_size}},
        {"Gameboy", {console_Gameboy_png, console_Gameboy_png_size}},
        {"GameboyColor", {console_GameboyColor_png, console_GameboyColor_png_size}},
        {"Genesis", {console_Genesis_png, console_Genesis_png_size}},
        {"MasterSystem", {console_MasterSystem_png, console_MasterSystem_png_size}},
        {"NES", {console_NES_png, console_NES_png_size}},
        {"NeoGeo", {console_NeoGeo_png, console_NeoGeo_png_size}},
        {"PSX", {console_PSX_png, console_PSX_png_size}},
        {"SNES", {console_SNES_png, console_SNES_png_size}},
        {"TurboGrafx16", {console_TurboGrafx16_png, console_TurboGrafx16_png_size}},
    };
    return m;
}
}  // namespace

bool console_png(const std::string& id, const unsigned char** data, size_t* size) {
    auto it = blobs().find(id);
    if (it == blobs().end()) return false;
    *data = it->second.data;
    *size = it->second.size;
    return true;
}

const ConsoleInfo* console_info(const std::string& id) {
    static const std::map<std::string, ConsoleInfo> m = {
        {"NES", {"Nintendo \xC2\xB7 1985"}},     {"SNES", {"Nintendo \xC2\xB7 1991"}},
        {"Genesis", {"Sega \xC2\xB7 1989"}},      {"MasterSystem", {"Sega \xC2\xB7 1986"}},
        {"Gameboy", {"Nintendo \xC2\xB7 1989"}},  {"GameboyColor", {"Nintendo \xC2\xB7 1998"}},
        {"GBA", {"Nintendo \xC2\xB7 2001"}},      {"TurboGrafx16", {"NEC \xC2\xB7 1989"}},
        {"PSX", {"Sony \xC2\xB7 1995"}},          {"NeoGeo", {"SNK \xC2\xB7 1990"}},
        {"Atari2600", {"Atari \xC2\xB7 1977"}},   {"Arcade", {"Arcade cores"}},
    };
    auto it = m.find(id);
    return it == m.end() ? nullptr : &it->second;
}

void ConsolePictures::set_lines(bool lines) {
    if (lines == lines_) return;
    lines_ = lines;
    for (auto& kv : cache_)
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    cache_.clear();
}

ConsolePictures::~ConsolePictures() {
    for (auto& kv : cache_)
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
}

SDL_Texture* ConsolePictures::get(SDL_Renderer* ren, const std::string& id, int* w, int* h) {
    auto it = cache_.find(id);
    if (it == cache_.end()) {
        Pic pic;
        auto b = blobs().find(id);
        const console_lines_entry* la = lines_ ? line_art(id) : nullptr;
        if (la) {
            // White lines whose brightness becomes how solid they are; tinted when drawn.
            int n = 0;
            pic.line = true;
            unsigned char* px = stbi_load_from_memory(la->data, int(la->size), &pic.w, &pic.h, &n, 1);
            if (px) {
                std::vector<uint8_t> rgba(size_t(pic.w) * pic.h * 4);
                for (size_t i = 0; i < size_t(pic.w) * pic.h; ++i) {
                    rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
                    rgba[i * 4 + 3] = px[i];
                }
                pic.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, pic.w, pic.h);
                if (pic.tex) {
                    SDL_UpdateTexture(pic.tex, nullptr, rgba.data(), pic.w * 4);
                    SDL_SetTextureBlendMode(pic.tex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(pic.tex, SDL_ScaleModeLinear);
                }
                stbi_image_free(px);
            }
        } else if (b != blobs().end()) {  // a photo (also when a system has no line art)
            int n = 0;
            unsigned char* px = stbi_load_from_memory(b->second.data, int(b->second.size), &pic.w, &pic.h, &n, 4);
            if (px) {
                pic.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, pic.w, pic.h);
                if (pic.tex) {
                    SDL_UpdateTexture(pic.tex, nullptr, px, pic.w * 4);
                    SDL_SetTextureBlendMode(pic.tex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(pic.tex, SDL_ScaleModeLinear);
                }
                stbi_image_free(px);
            }
        }
        it = cache_.emplace(id, pic).first;
    }
    if (it->second.line && it->second.tex) SDL_SetTextureColorMod(it->second.tex, tint_r_, tint_g_, tint_b_);
    if (w) *w = it->second.w;
    if (h) *h = it->second.h;
    return it->second.tex;
}

}  // namespace spark
