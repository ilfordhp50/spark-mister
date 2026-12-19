// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Lists the files inside a .zip by reading its central directory. Nothing is
// decompressed: MiSTer Main opens "folder/set.zip/game.sfc" paths itself, so
// Spark only needs the names.
#include "zip.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace spark {

static uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

bool zip_list(const std::string& path, std::vector<std::string>& names, size_t max_entries) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    bool ok = false;
    std::vector<uint8_t> tail;
    off_t size = 0;  // off_t: zips over 2 GB too
    if (fseeko(f, 0, SEEK_END) == 0) size = ftello(f);
    if (size >= 22) {
        // The end-of-central-directory record is in the last 64 KiB + 22 bytes.
        off_t want = size < 65557 ? size : 65557;
        tail.resize(size_t(want));
        if (fseeko(f, size - want, SEEK_SET) == 0 && std::fread(tail.data(), 1, tail.size(), f) == tail.size()) {
            for (long i = long(want) - 22; i >= 0; --i) {
                const uint8_t* e = tail.data() + i;
                if (rd32(e) != 0x06054b50) continue;
                uint32_t count = rd16(e + 10);
                uint32_t cd_size = rd32(e + 12);
                uint32_t cd_off = rd32(e + 16);
                if (cd_off == 0xFFFFFFFFu || cd_size > 64u * 1024 * 1024 || off_t(cd_off) + off_t(cd_size) > size) break;  // zip64 or bogus
                std::vector<uint8_t> cd(cd_size);
                if (fseeko(f, off_t(cd_off), SEEK_SET) != 0 || std::fread(cd.data(), 1, cd.size(), f) != cd.size()) break;
                size_t p = 0;
                for (uint32_t n = 0; n < count && p + 46 <= cd.size(); ++n) {
                    const uint8_t* h = cd.data() + p;
                    if (rd32(h) != 0x02014b50) break;
                    uint16_t name_len = rd16(h + 28), extra_len = rd16(h + 30), comment_len = rd16(h + 32);
                    if (p + 46 + name_len > cd.size()) break;
                    std::string name(reinterpret_cast<const char*>(h + 46), name_len);
                    if (!name.empty() && name.back() != '/') names.push_back(std::move(name));
                    if (names.size() >= max_entries) break;
                    p += 46 + size_t(name_len) + extra_len + comment_len;
                }
                ok = true;
                break;
            }
        }
    }
    std::fclose(f);
    return ok;
}

}  // namespace spark
