#!/usr/bin/env python3
# Spark - a games-first front end for MiSTer FPGA
# Copyright (C) 2026 Casey (ilfordhp50)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turn a rig shot (NAME.fb + NAME.state + NAME.osd) into NAME.png: what the
TV would show. The Linux framebuffer when Main has it on screen, otherwise a
placeholder for the menu background or the running core, with the OSD's
text on top when the OSD is open.

Usage: compose.py OUT_DIR   (converts every .fb in it)
"""
import pathlib
import sys

from PIL import Image, ImageDraw

W, H = 640, 480


def read_kv(path):
    out = {}
    if path.exists():
        for line in path.read_text(errors="replace").splitlines():
            k, _, v = line.partition("=")
            out[k] = v
    return out


def compose(fb_path):
    stem = fb_path.with_suffix("")
    state = read_kv(stem.with_suffix(".state"))
    osd = read_kv(stem.with_suffix(".osd"))
    if state.get("fb") == "linux":
        raw = fb_path.read_bytes()[: W * H * 4]
        img = Image.frombuffer("RGB", (W, H), raw, "raw", "BGRX", 0, 1)
    else:
        img = Image.new("RGB", (W, H), (40, 40, 48) if state.get("fb") == "menu_bg" else (0, 70, 0))
        d = ImageDraw.Draw(img)
        label = "MiSTer menu background" if state.get("fb") == "menu_bg" else f"core running: {state.get('core', '?')}"
        d.text((20, H - 30), label, fill=(200, 200, 200))
    if state.get("osd") == "1":
        d = ImageDraw.Draw(img)
        lines = sorted((int(k), v) for k, v in osd.items() if k.isdigit())
        top = 60
        d.rectangle((120, top - 30, 520, top + 16 * 17), fill=(20, 20, 20), outline=(255, 255, 255))
        d.text((130, top - 24), osd.get("title", ""), fill=(255, 220, 120))
        for n, text in lines:
            if n < 17:
                d.text((130, top + n * 16), "".join(c if 32 <= ord(c) < 127 else " " for c in text), fill=(255, 255, 255))
    img.save(stem.with_suffix(".png"))
    return stem.with_suffix(".png")


if __name__ == "__main__":
    for fb in sorted(pathlib.Path(sys.argv[1]).glob("*.fb")):
        print(compose(fb))
