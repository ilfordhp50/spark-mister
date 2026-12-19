#!/bin/bash
# Spark - a games-first front end for MiSTer FPGA
# Copyright (C) 2026 Casey (ilfordhp50)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Runs one scenario in the test rig with a given Spark build:
#   tools/mister-sim/run.sh SCENARIO.sh [SPARK_BINARY] [WORK]
# Screenshots (.png), Spark's and Main's logs end up in WORK/share/out.
# Exits 1 if the scenario reported a failure.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
SCENARIO=$(realpath "$1")
SPARK=$(realpath "${2:-$ROOT/build/mister/spark}")
WORK=$(realpath "${3:-$ROOT/build/mister-sim}")
S="$WORK/share"

[ -f "$WORK/initramfs.gz" ] || "$HERE/build.sh" "$WORK"
rm -rf "$S" && mkdir -p "$S/bin" "$S/out"
cp "$WORK/main/bin/MiSTer" "$WORK/siminput" "$S/bin/"
cp "$HERE/rig.sh" "$S/rig.sh"
cp "$SCENARIO" "$S/scenario.sh"

# The SD card: fake games, cores the pretend FPGA can "load", Spark installed.
"$ROOT/tools/make-fake-sd.sh" "$S/sd" >/dev/null
for f in "$S"/sd/_Console/*.rbf "$S"/sd/_Computer/*.rbf "$S"/sd/_Other/*.rbf "$S"/sd/_Unstable/*.rbf; do echo core > "$f"; done
echo menu > "$S/sd/menu.rbf"
mkdir -p "$S/sd/spark" "$S/sd/Scripts" "$S/sd/linux"
cp "$SPARK" "$S/sd/spark/spark"
cp "$ROOT/dist/spark/spark_boot.sh" "$S/sd/spark/"
cp "$ROOT"/dist/Scripts/*.sh "$S/sd/Scripts/"

echo "== $(basename "$SCENARIO")"
timeout 900 qemu-system-arm -M virt -cpu cortex-a15 -smp 2 -m 1024 \
    -kernel "$WORK/dl/vmlinuz" -initrd "$WORK/initramfs.gz" -append "console=ttyAMA0 quiet panic=-1" \
    -no-reboot -nographic -nic none -device virtio-gpu-pci,xres=640,yres=480 \
    -fsdev local,id=h,path="$S",security_model=none -device virtio-9p-device,fsdev=h,mount_tag=host \
    > "$S/out/console.log" 2>&1 || true
sed -n '/rig: start/,/rig: end/p' "$S/out/console.log" | grep -v "^rig: \(start\|end\)$"
cp "$S/sd/spark/spark.log" "$S/out/spark.log" 2>/dev/null || true
python3 "$HERE/compose.py" "$S/out" >/dev/null
if ! grep -q "rig: end" "$S/out/console.log"; then
    echo "The VM didn't finish (see $S/out/console.log)"; exit 1
fi
if [ -s "$S/out/failures" ]; then echo "FAILED"; exit 1; fi
echo "passed"
