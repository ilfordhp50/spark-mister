// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Composed" box art, laid out like muOS / Skraper's box mix: the box on the
// left, a round region flag at the top right, and the game's cartridge (or
// disc) in front at the bottom right. Spark draws the cartridge itself, one
// shape per system, with the game's own cover as its label.
//
// The layout follows the box mix XML from antiKk's muOS-Artwork
// (https://github.com/antiKk/muOS-Artwork); nothing from it is copied here.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace spark::artcompose {

// Straight-alpha RGBA, 4 bytes a pixel, rows top to bottom.
struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

// The cartridge or disc for a Spark system id ("SNES", "PSX"...), "" for
// systems drawn without one (Arcade).
std::string support_for(const std::string& system_id);
// The flag for a file name's region tags: "USA", "Japan", "Europe", "World",
// or "" for none (Arcade).
std::string region_for(const std::string& system_id, const std::string& file_stem);

// The finished picture, laid out on a w x h canvas (4:3 suits it). With
// trim, the empty space around the pieces is cut off, so a squarer box
// doesn't leave a wide empty band at its side.
// A picture to use as is: straight-alpha RGBA.
struct Piece {
    const uint8_t* rgba = nullptr;
    int w = 0, h = 0;
};

// photo: the real cartridge or disc, shown instead of the drawn one.
// label: a scan of its label, put on the drawn one instead of the cover.
Picture compose(const uint8_t* cover_rgba, int cw, int ch, const std::string& support, const std::string& region,
                int w, int h, bool trim = true, const Piece* photo = nullptr, const Piece* label = nullptr);

}  // namespace spark::artcompose
