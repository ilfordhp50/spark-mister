#!/usr/bin/env python3
# Spark - a games-first front end for MiSTer FPGA
# Copyright (C) 2026 Casey (ilfordhp50)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Patch a MiSTer Main checkout to run on the pretend FPGA in sim_fpga.cpp.

Usage: patch_main.py MAIN_DIR
Every replacement must match exactly once, so a change upstream fails loudly
instead of building a Main that touches real hardware addresses.
"""
import pathlib
import shutil
import sys

main = pathlib.Path(sys.argv[1])
here = pathlib.Path(__file__).resolve().parent

DECLS = """
// --- Spark test rig (tools/mister-sim) ---
void sim_gpo_write(uint32_t v);
int sim_gpi_read();
int sim_load_core(const char* path);
void sim_reboot(int cold);
void* sim_shmem_map(uint32_t address, uint32_t size);
void sim_osd_line(int n, const char* s, int selected);
void sim_osd_title(const char* s);
void sim_osd_visible(int on);
"""

PATCHES = {
    "fpga_io.cpp": [
        ('#include "fpga_io.h"\n', '#include "fpga_io.h"\n' + DECLS),
        ("\twritel(value, (void*)(SOCFPGA_MGR_ADDRESS + 0x10));\n", "\tsim_gpo_write(value);\n"),
        ("#define fpga_gpo_writeN(value) writel((value), (void*)(SOCFPGA_MGR_ADDRESS + 0x10))",
         "#define fpga_gpo_writeN(value) sim_gpo_write(value)"),
        ("#define fpga_gpi_read() (int)readl((void*)(SOCFPGA_MGR_ADDRESS + 0x14))",
         "#define fpga_gpi_read() sim_gpi_read()"),
        ("ret = socfpga_load(p, sz);", "(void)p; (void)sz; ret = sim_load_core(path);"),
        ("static void do_bridge(uint32_t enable)\n{\n", "static void do_bridge(uint32_t enable)\n{\n\tif (enable >= 0) return;\n"),
        ("void reboot(int cold)\n{\n", "void reboot(int cold)\n{\n\tsim_reboot(cold);\n"),
        ("\treturn fpgamgr_test_fpga_ready();\n", "\treturn 1;\n"),
    ],
    "shmem.cpp": [
        ('#include "shmem.h"\n', '#include "shmem.h"\n' + DECLS),
        ("void *shmem_map(uint32_t address, uint32_t size)\n{\n",
         "void *shmem_map(uint32_t address, uint32_t size)\n{\n\treturn sim_shmem_map(address, size);\n"),
    ],
    "osd.cpp": [
        ('#include "osd.h"\n', '#include "osd.h"\n' + DECLS),
        ("void OsdSetTitle(const char *s, int a)\n{\n", "void OsdSetTitle(const char *s, int a)\n{\n\tsim_osd_title(s);\n"),
        ("void OsdEnable(unsigned char mode)\n{\n", "void OsdEnable(unsigned char mode)\n{\n\tsim_osd_visible(1);\n"),
        ("void InfoEnable(int x, int y, int width, int height)\n{\n",
         "void InfoEnable(int x, int y, int width, int height)\n{\n\tsim_osd_visible(1);\n"),
        ("void OsdDisable()\n{\n", "void OsdDisable()\n{\n\tsim_osd_visible(0);\n"),
        ("void OsdWriteOffset(unsigned char n, const char *s, unsigned char invert, unsigned char stipple, char offset, char leftchar, char usebg, int maxinv, int mininv)\n{\n",
         "void OsdWriteOffset(unsigned char n, const char *s, unsigned char invert, unsigned char stipple, char offset, char leftchar, char usebg, int maxinv, int mininv)\n{\n\tif (!offset) sim_osd_line(n, s, invert);\n"),
    ],
}

for name, edits in PATCHES.items():
    p = main / name
    s = p.read_text(errors="surrogateescape")
    if "Spark test rig" in s:
        sys.exit(f"{name} is already patched")
    for old, new in edits:
        n = s.count(old)
        if n != 1:
            sys.exit(f"{name}: expected 1 match, found {n}: {old[:60]!r}")
        s = s.replace(old, new)
    p.write_text(s, errors="surrogateescape")

shutil.copy(here / "sim_fpga.cpp", main / "sim_fpga.cpp")
print("patched", main)
