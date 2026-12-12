// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Composed box art: every cartridge, the disc and every flag draw, the
// pieces land where the layout puts them, and regions are read right.
// With a folder argument, also writes each picture there as a .ppm.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/artcompose.h"

using namespace spark::artcompose;

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

static int alpha(const Picture& p, int x, int y) { return p.rgba[(size_t(y) * p.w + x) * 4 + 3]; }

static void write_ppm(const Picture& p, const std::string& file) {
    FILE* f = std::fopen(file.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", p.w, p.h);
    for (size_t i = 0; i < size_t(p.w) * p.h; ++i) {
        int a = p.rgba[i * 4 + 3];
        for (int k = 0; k < 3; ++k) {  // over the theme's dark background
            int bg = k == 2 ? 26 : 14;
            std::fputc((p.rgba[i * 4 + k] * a + bg * (255 - a)) / 255, f);
        }
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    // A made-up portrait cover: a gradient with a white frame.
    const int cw = 300, ch = 420;
    std::vector<uint8_t> cover(size_t(cw) * ch * 4);
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            uint8_t* p = &cover[(size_t(y) * cw + x) * 4];
            bool frame = x < 8 || y < 8 || x >= cw - 8 || y >= ch - 8;
            p[0] = frame ? 255 : uint8_t(40 + x * 200 / cw);
            p[1] = frame ? 255 : uint8_t(30 + y * 150 / ch);
            p[2] = frame ? 255 : 160;
            p[3] = 255;
        }

    // Supports for Spark's systems.
    CHECK(support_for("SNES") == "snes");
    CHECK(support_for("PSX") == "disc");
    CHECK(support_for("GameboyColor") == "gbc");
    CHECK(support_for("Arcade").empty());

    // Regions: USA wins over Japan, countries count as Europe, none = World.
    CHECK(region_for("SNES", "Super Metroid (Japan, USA) (En,Ja)") == "USA");
    CHECK(region_for("SNES", "Chrono Trigger (Japan)") == "Japan");
    CHECK(region_for("Genesis", "Gods (Europe)") == "Europe");
    CHECK(region_for("Genesis", "Gods (Germany)") == "Europe");
    CHECK(region_for("GBA", "Tetris (World)") == "World");
    CHECK(region_for("NES", "Some Homebrew") == "World");
    CHECK(region_for("NES", "Contra (U) [!]") == "USA");
    CHECK(region_for("Arcade", "Metal Slug (USA)").empty());

    const char* kinds[] = {"genesis", "snes", "nes", "gb", "gbc", "gba", "hucard", "neogeo", "a2600", "sms", "disc", ""};
    const char* regions[] = {"USA", "Japan", "Europe", "World", ""};
    int n = 0;
    for (const char* k : kinds)
        for (const char* r : regions) {
            Picture p = compose(cover.data(), cw, ch, k, r, 256, 192, false);
            CHECK(p.w == 256 && p.h == 192 && p.rgba.size() == size_t(256) * 192 * 4);
            // The box (a portrait cover is 110 x 154 here, right edge at 80%).
            CHECK(alpha(p, 150, 100) == 255);
            // The top-left corner and bottom-left corner stay empty.
            CHECK(alpha(p, 2, 2) == 0);
            CHECK(alpha(p, 2, 189) == 0);
            // The flag (top right) is there only with a region.
            int fa = alpha(p, 200, 22);
            CHECK(*r ? fa > 200 : fa == 0);
            // The cartridge or disc (bottom right) only with a support.
            bool disc = std::string(k) == "disc";
            int sa = disc ? alpha(p, 215, 150) : alpha(p, 240, 175);
            if (*k) CHECK(sa > 200);
            if (argc > 1) write_ppm(p, std::string(argv[1]) + "/" + (*k ? k : "none") + "-" + (*r ? r : "none") + ".ppm");
            ++n;
        }
    // Arcade: just the box, nothing to its right.
    Picture a = compose(cover.data(), cw, ch, "", "", 256, 192, false);
    CHECK(alpha(a, 240, 175) == 0);

    // Trimmed: the empty band left of a portrait box is gone, and what's
    // drawn reaches (nearly) every edge.
    for (const char* k : {"snes", "gb", "disc", ""}) {
        Picture t = compose(cover.data(), cw, ch, k, "USA", 256, 192);
        CHECK(t.w < 200 && t.h <= 192 && t.w > 60 && t.h > 60);
        auto col_has = [&](int x) {
            for (int y = 0; y < t.h; ++y)
                if (alpha(t, x, y) > 30) return true;
            return false;
        };
        auto row_has = [&](int y) {
            for (int x = 0; x < t.w; ++x)
                if (alpha(t, x, y) > 30) return true;
            return false;
        };
        CHECK(col_has(3) && col_has(t.w - 4) && row_has(3) && row_has(t.h - 4));
    }

    if (fails) {
        std::fprintf(stderr, "%d check(s) failed\n", fails);
        return 1;
    }
    std::printf("artcompose: %d pictures composed, all checks passed\n", n);
    return 0;
}
