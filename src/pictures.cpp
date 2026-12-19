// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pictures.h"

extern const uint8_t pic_about_casey_png[];
extern const size_t pic_about_casey_png_size;
extern const uint8_t pic_christmas_night_png[];
extern const size_t pic_christmas_night_png_size;
extern const uint8_t pic_christmas_tree_png[];
extern const size_t pic_christmas_tree_png_size;

namespace spark {

bool picture(const std::string& name, const uint8_t** data, size_t* size) {
    struct P { const char* name; const uint8_t* data; const size_t* size; };
    static const P kAll[] = {
        {"about-casey", pic_about_casey_png, &pic_about_casey_png_size},
        {"christmas-night", pic_christmas_night_png, &pic_christmas_night_png_size},
        {"christmas-tree", pic_christmas_tree_png, &pic_christmas_tree_png_size},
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
