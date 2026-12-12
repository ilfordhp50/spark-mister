#!/bin/bash
# Spark - a games-first front end for MiSTer FPGA
# Copyright (C) 2026 Casey (ilfordhp50)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds the test rig in WORK (default build/mister-sim):
#   - MiSTer Main from source (pinned commit), patched to run on sim_fpga.cpp
#   - an armhf Ubuntu kernel and a busybox initramfs for qemu-system-arm
#   - siminput (virtual keyboard + gamepad)
# Needs: arm-linux-gnueabihf-gcc/g++, qemu-system-arm, curl, cpio, zstd, git.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=$(mkdir -p "${1:-build/mister-sim}" && cd "${1:-build/mister-sim}" && pwd)
MAIN_REPO=https://github.com/MiSTer-devel/Main_MiSTer
MAIN_COMMIT=75bce76
PORTS=http://ports.ubuntu.com/ubuntu-ports
cd "$WORK"

# --- MiSTer Main
if [ ! -x main/bin/MiSTer ] || [ "$HERE/sim_fpga.cpp" -nt main/bin/MiSTer ] || [ "$HERE/patch_main.py" -nt main/bin/MiSTer ]; then
    rm -rf main
    git clone -q "$MAIN_REPO" main
    git -C main checkout -q "$MAIN_COMMIT"
    python3 "$HERE/patch_main.py" main
    make -C main BASE=arm-linux-gnueabihf \
        CC="arm-linux-gnueabihf-gcc -U_TIME_BITS -D_TIME_BITS=32 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard" \
        -j"$(nproc)" >main-build.log 2>&1 || { tail -30 main-build.log; exit 1; }
fi

# --- kernel, the few modules the VM needs, busybox (newest in Ubuntu 24.04
# updates). Only those are kept in dl/, so it caches small.
if [ ! -f dl/vmlinuz ]; then
    rm -rf dl && mkdir -p dl/tmp dl/mods && cd dl/tmp
    curl -sfL "$PORTS/dists/noble-updates/main/binary-armhf/Packages.gz" -o Packages.gz
    pick() { zcat Packages.gz | awk -v re="$1" '$1=="Package:" && $2 ~ re {p=$2} p && $1=="Filename:" {print $2; p=""}' | sort -V | tail -1; }
    IMG=$(pick '^linux-image-[0-9.-]+-generic$')
    VER=$(basename "$IMG" | sed 's/linux-image-\(.*-generic\)_.*/\1/')
    for f in "$IMG" "$(pick "^linux-modules-$VER\$")" "$(pick '^busybox-static$')"; do
        [ -n "$f" ] || { echo "package not found in the Ubuntu index"; exit 1; }
        curl -sfLO "$PORTS/$f"
    done
    mkdir x && for d in *.deb; do dpkg-deb -x "$d" x; done
    for m in drivers/virtio/virtio_dma_buf drivers/gpu/drm/virtio/virtio-gpu fs/netfs/netfs net/9p/9pnet \
             net/9p/9pnet_virtio fs/9p/9p; do
        zstd -dqf x/lib/modules/*/kernel/$m.ko.zst -o ../mods/$(basename $m).ko
    done
    cp x/usr/bin/busybox ../busybox
    cp x/boot/vmlinuz-* ../vmlinuz
    cd ../.. && rm -rf dl/tmp
fi

# --- initramfs: busybox, the modules, glibc and Main's libraries
rm -rf initramfs && mkdir -p initramfs/{bin,proc,sys,dev,tmp,host,mods,lib,media,run,root,etc}
cp dl/busybox initramfs/bin/
cp dl/mods/*.ko initramfs/mods/
for f in ld-linux-armhf.so.3 libc.so.6 libm.so.6 libstdc++.so.6 libgcc_s.so.1 libdl.so.2 libpthread.so.0 librt.so.1; do
    cp -L /usr/arm-linux-gnueabihf/lib/$f initramfs/lib/
done
L=main/lib
cp $L/imlib2/libImlib2.so initramfs/lib/libImlib2.so.1
cp $L/imlib2/libbz2.so initramfs/lib/libbz2.so.1.0
cp $L/imlib2/libpng16.so initramfs/lib/libpng16.so.16
cp $L/imlib2/libz.so initramfs/lib/libz.so.1
cp $L/imlib2/libfreetype.so initramfs/lib/libfreetype.so.6
cp $L/bluetooth/libbluetooth.so initramfs/lib/libbluetooth.so.3
cp "$HERE/init" initramfs/init
mkdir -p initramfs/sbin && cp "$HERE/agetty" initramfs/sbin/agetty
chmod +x initramfs/init initramfs/sbin/agetty
(cd initramfs && find . | cpio -o -H newc 2>/dev/null | gzip -1 >../initramfs.gz)

# --- siminput
arm-linux-gnueabihf-gcc -O2 -static -o siminput "$HERE/siminput.c"
echo "rig ready in $WORK"
