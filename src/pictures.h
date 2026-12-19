// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace spark {
// Pictures built into Spark (assets/pictures): a theme's own backdrop and the
// ready-made wallpapers offered on the upload page. Names are file names
// without ".png", like "christmas-tree".
bool picture(const std::string& name, const uint8_t** data, size_t* size);
// The picture a built-in theme shows behind the menus, or "" for none.
const char* theme_picture(const std::string& theme_id);
}  // namespace spark
