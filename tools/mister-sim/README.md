# MiSTer test rig

The real MiSTer Main, built from source, running in an ARM Linux VM on a
pretend FPGA, with Spark installed on a fake SD card. Tests drive it with a
virtual keyboard and gamepad, read Spark's log and MiSTer's on-screen menu,
and save what the TV would show as PNGs.

It caught both Stage 1 bugs found on hardware when run against the builds
that had them: the menu button doing nothing after Spark started from
Scripts, and MiSTer locking up when a script ran while Spark sat behind
MiSTer's menu.

## Running it

```bash
tools/mister-sim/run.sh tools/mister-sim/scenarios/boot-launch-return.sh
```

The first run builds the rig in `build/mister-sim` (about 30 s: clones and
builds Main, downloads an Ubuntu armhf kernel and busybox). Each scenario
takes about a minute. Output: `build/mister-sim/share/out/` (`*.png`,
`spark.log`, `main.log`, `console.log`). Pass a Spark binary as the second
argument to test another build.

Needs: `arm-linux-gnueabihf-gcc`/`g++`, `qemu-system-arm`, `cpio`, `zstd`,
`python3-pil`, `curl`, `git`. CI runs every scenario after each build and
uploads the screenshots (`rig-screenshots`).

## How it works

- `patch_main.py` routes Main's FPGA register access, core loading, `/dev/mem`
  mappings and OSD text to `sim_fpga.cpp`. Every patch must match exactly
  once, so an upstream change fails loudly. Main is pinned in `build.sh`.
- The pretend FPGA reports a core named after the last `.rbf` loaded (MENU,
  SNES, ...), answers the SPI handshake, and tracks what's on screen:
  `/dev/shm/sim/state` (`core`, `fb` = `linux` | `menu_bg` | `off`, `osd`)
  and `/dev/shm/sim/osd` (title and lines; `>` marks the selected line).
- Loading a core restarts Main, as on hardware. A tap on the OSD's Reboot
  loads `menu.rbf`.
- `siminput` makes "Sim Keyboard" and "Sim Pad"; Main maps the pad's D-pad to
  arrow keys as it does for real pads.
- `/sbin/agetty` and `/bin/bash` are small stand-ins so Main can run scripts
  from its Scripts menu on tty2.

## Writing a scenario

A scenario is a shell script sourced inside the VM with `rig.sh`'s helpers:
`start_main`, `press` (`enter`, `esc`, `f12`, `up`/`down`/`left`/`right`,
`a`, `b`, `home`, or `key N` / `pad N`), `cmd` (to `/dev/MiSTer_cmd`),
`wait_core`, `wait_log`, `wait_state`, `expect_state`, `osd`, `osd_system`,
`osd_pick TEXT`, `shot NAME`, `fail`.

## What it doesn't cover

No real cores run, so nothing about games themselves; no video modes or
scaling; no real controllers (the 8BitDo's missing B is a quirk of that pad);
colors on a TV. Those still need the MiSTer.
