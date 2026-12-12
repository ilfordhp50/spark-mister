// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A pretend FPGA for MiSTer Main, so the real Main can run in a Linux VM.
// patch_main.py routes Main's FPGA register access (GPO/GPI), core loading,
// the bridges, /dev/mem mappings and the OSD text through these functions.
//
// What the "FPGA" does:
// - reports a generic core whose config string starts with the name of the
//   last core loaded (MENU, SNES, ...), kept in /dev/shm/sim/core;
// - answers the SPI handshake, and remembers whether Main has the HPS
//   framebuffer on screen (UIO_SET_FBUF) and which one;
// - keeps the OSD's lines and visibility.
// State for tests and screenshots is written to /dev/shm/sim/state and
// /dev/shm/sim/osd.

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

const char* kDir = "/dev/shm/sim";
constexpr uint32_t STROBE = 1u << 17;
constexpr uint32_t FPGA_EN = 1u << 18, OSD_EN = 1u << 19, IO_EN = 1u << 20;
constexpr uint16_t UIO_GET_STRING = 0x14, UIO_SET_FBUF = 0x2F, UIO_KEYBOARD = 0x05;

uint32_t gpo = 0;
uint16_t resp = 0;
bool ack = false;

// Current SPI transaction.
uint32_t sel = 0;  // chip selects at the start of the transaction
int pos = 0;       // words seen since the select
uint16_t cmd = 0;
std::string confstr;
uint16_t fbuf[10];

// Screen state, as the TV would see it.
std::string core = "MENU";
std::string fb = "off";  // off (core video) | linux | menu_bg
bool osd_visible = false;
std::string osd_lines[32];
std::string osd_title;

void ensure_dir() { mkdir(kDir, 0755); }

void write_file(const char* name, const std::string& s) {
    ensure_dir();
    std::string path = std::string(kDir) + "/" + name, tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return;
    std::fputs(s.c_str(), f);
    std::fclose(f);
    std::rename(tmp.c_str(), path.c_str());
}

void save_state() {
    write_file("state", "core=" + core + "\nfb=" + fb + "\nosd=" + (osd_visible ? "1" : "0") + "\n");
}

void save_osd() {
    std::string s = "title=" + osd_title + "\n";
    for (int i = 0; i < 32; ++i)
        if (!osd_lines[i].empty()) s += std::to_string(i) + "=" + osd_lines[i] + "\n";
    write_file("osd", s);
}

void load_core_name() {
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    FILE* f = std::fopen("/dev/shm/sim/core", "r");
    if (f) {
        char buf[128] = {};
        if (std::fgets(buf, sizeof buf, f)) {
            buf[strcspn(buf, "\r\n")] = 0;
            if (buf[0]) core = buf;
        }
        std::fclose(f);
    }
    confstr = core + ";;";
    save_state();
}

void end_transaction() {
    if ((sel & IO_EN) && cmd == UIO_SET_FBUF && pos >= 2) {
        if (!(fbuf[0] & 0x8000)) {
            fb = "off";
        } else {
            uint32_t addr = fbuf[1] | (uint32_t(fbuf[2]) << 16);
            // Main's buffers start at FB_ADDR (0x22000000): the Linux console
            // framebuffer 4096 bytes in, the menu backgrounds after it.
            fb = addr == 0x22000000u + 4096 ? "linux" : "menu_bg";
        }
        save_state();
    }
    sel = 0;
    pos = 0;
    cmd = 0;
}

// SIM_TRACE=1: log the first word of every transaction (repeats folded).
void trace(uint32_t selects, uint16_t w) {
    static int on = -1;
    if (on < 0) on = std::getenv("SIM_TRACE") != nullptr;
    if (!on) return;
    static uint32_t last_sel = 0;
    static uint16_t last_w = 0;
    static long repeats = 0;
    if (selects == last_sel && w == last_w) {
        if (++repeats % 10000 == 0) std::fprintf(stderr, "sim: ... repeated %ld times\n", repeats);
        return;
    }
    if (repeats) std::fprintf(stderr, "sim: (previous repeated %ld times)\n", repeats);
    repeats = 0;
    last_sel = selects;
    last_w = w;
    std::fprintf(stderr, "sim: %s%s%s cmd 0x%02x\n", selects & IO_EN ? "IO " : "", selects & OSD_EN ? "OSD " : "",
                 selects & FPGA_EN ? "FPGA " : "", w);
}

void word(uint16_t w) {
    if (pos == 0) trace(sel, w);
    if (sel & IO_EN) {
        if (pos == 0) {
            cmd = w;
            resp = cmd == UIO_SET_FBUF ? 1 : 0;
        } else if (cmd == UIO_GET_STRING) {
            int i = pos - 1;
            resp = i < int(confstr.size()) ? uint8_t(confstr[i]) : 0;
        } else {
            if (cmd == UIO_SET_FBUF && pos - 1 < 10) fbuf[pos - 1] = w;
            // Keys Main passes to the core, as PS/2 bytes (F1 = 05, Alt = 11,
            // F0 = released): lets scenarios check what reached the game.
            if (cmd == UIO_KEYBOARD) std::fprintf(stderr, "sim: core key %02x\n", w & 0xff);
            resp = 0;
        }
    } else {
        resp = 0;
    }
    ++pos;
}

// Main's output goes to a log file: flush it line by line.
__attribute__((constructor)) void line_buffered_stdout() { setvbuf(stdout, nullptr, _IOLBF, 0); }

}  // namespace

void sim_gpo_write(uint32_t v) {
    load_core_name();
    uint32_t selects = v & (FPGA_EN | OSD_EN | IO_EN);
    uint32_t old_selects = gpo & (FPGA_EN | OSD_EN | IO_EN);
    if (selects != old_selects) {
        if (old_selects) end_transaction();
        if (selects) {
            sel = selects;
            pos = 0;
        }
    }
    bool rise = (v & STROBE) && !(gpo & STROBE);
    gpo = v;
    if (rise) {
        word(uint16_t(v & 0xFFFF));
        ack = true;
    } else if (!(v & STROBE)) {
        ack = false;
    }
}

int sim_gpi_read() {
    load_core_name();
    if (!(gpo & 0x80000000u)) return int((0x5CA623u << 8) | 0xA4);  // core id: generic core
    return int((ack ? STROBE : 0) | resp);
}

int sim_load_core(const char* path) {
    const char* base = std::strrchr(path, '/');
    base = base ? base + 1 : path;
    std::string name = base;
    size_t cut = name.find_first_of("_.");
    if (cut != std::string::npos) name.resize(cut);
    for (auto& c : name) c = char(std::toupper(uint8_t(c)));
    if (name.empty()) name = "UNKNOWN";
    write_file("core", name + "\n");
    std::fprintf(stderr, "sim: loaded core %s (%s)\n", name.c_str(), path);
    return 0;
}

void sim_reboot(int cold) {
    std::fprintf(stderr, "sim: %s reboot requested\n", cold ? "cold" : "warm");
    write_file("core", "MENU\n");
    write_file("reboot", cold ? "cold\n" : "warm\n");
    _exit(0);
}

// /dev/mem stand-in: every physical range is a file in /dev/shm/sim, so it
// survives Main restarting itself and can be read for screenshots.
void* sim_shmem_map(uint32_t address, uint32_t size) {
    ensure_dir();
    char path[64];
    std::snprintf(path, sizeof path, "%s/mem_%08x", kDir, address);
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return nullptr;
    struct stat st;
    if (fstat(fd, &st) == 0 && st.st_size < off_t(size) && ftruncate(fd, size) != 0) {
        close(fd);
        return nullptr;
    }
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return p == MAP_FAILED ? nullptr : p;
}

// Selected lines are drawn inverted; they get a ">" here.
void sim_osd_line(int n, const char* s, int selected) {
    if (n < 0 || n >= 32) return;
    osd_lines[n] = std::string(selected ? ">" : " ") + (s ? s : "");
    save_osd();
}

void sim_osd_title(const char* s) {
    osd_title = s ? s : "";
    save_osd();
}

void sim_osd_visible(int on) {
    load_core_name();
    osd_visible = on != 0;
    save_state();
}
