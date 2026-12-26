// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pictures.h"

extern const uint8_t pic_christmas_night_png[];
extern const size_t pic_christmas_night_png_size;
extern const uint8_t pic_christmas_tree_png[];
extern const size_t pic_christmas_tree_png_size;
extern const uint8_t pic_look_sharp_png[];
extern const size_t pic_look_sharp_png_size;
extern const uint8_t pic_look_smooth_png[];
extern const size_t pic_look_smooth_png_size;
extern const uint8_t pic_look_scanlines_png[];
extern const size_t pic_look_scanlines_png_size;
extern const uint8_t pic_look_crt_png[];
extern const size_t pic_look_crt_png_size;
extern const uint8_t pic_look_arcade_png[];
extern const size_t pic_look_arcade_png_size;
extern const uint8_t pic_look_lcd_png[];
extern const size_t pic_look_lcd_png_size;

namespace spark {

bool picture(const std::string& name, const uint8_t** data, size_t* size) {
    struct P { const char* name; const uint8_t* data; const size_t* size; };
    static const P kAll[] = {
        {"christmas-night", pic_christmas_night_png, &pic_christmas_night_png_size},
        {"christmas-tree", pic_christmas_tree_png, &pic_christmas_tree_png_size},
        {"look-sharp", pic_look_sharp_png, &pic_look_sharp_png_size},
        {"look-smooth", pic_look_smooth_png, &pic_look_smooth_png_size},
        {"look-scanlines", pic_look_scanlines_png, &pic_look_scanlines_png_size},
        {"look-crt", pic_look_crt_png, &pic_look_crt_png_size},
        {"look-arcade", pic_look_arcade_png, &pic_look_arcade_png_size},
        {"look-lcd", pic_look_lcd_png, &pic_look_lcd_png_size},
    };
    for (const P& p : kAll)
        if (name == p.name) {
            *data = p.data;
            *size = *p.size;
            return true;
        }
    return false;
}

const char* theme_picture(const std::string& theme_id) {
    if (theme_id.compare(0, 9, "christmas") == 0) return "christmas-night";
    return "";
}

}  // namespace spark
