#!/usr/bin/env bash
# Filters: picking a look writes preset_default into the core's section of
# MiSTer.ini, writes Spark's preset file, and moves the core's own saved video
# settings out of the way (they'd win over the preset); MiSTer's own setting
# takes the line out again and puts them back.
#   tools/test-screenlook.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap '[ -n "${KEEP:-}" ] || rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
S="$T/sd"
# MiSTer's filters, as update_all installs them (empty stand-ins).
mkdir -p "$S/filters/Upscaling - Recommended" "$S/filters/Scanlines - Adaptive" "$S/filters/LCD - General" \
         "$S/gamma/Pure_Gamma" "$S/gamma/Contrast_Boost" "$S/shadow_masks/Simple (Monochrome)" \
         "$S/presets/General Hardware" "$S/config"
for f in "No Interpolation.txt" "Upscaling - Recommended/GS_Sharpness_085.txt" "Upscaling - Recommended/GS_Sharpness_070.txt" \
         "Upscaling - Recommended/GS_Sharpness_045.txt" "Scanlines - Adaptive/SLA_Dk_030_Br_080.txt" \
         "Scanlines - Adaptive/SLA_Dk_060_Br_080.txt"; do : > "$S/filters/$f"; done
: > "$S/gamma/Pure_Gamma/gamma_115.txt"
: > "$S/shadow_masks/MG Stripe (Magenta Green).txt"
# A preset of the player's own, and one that needs a filter that isn't there.
printf 'hfilter=No Interpolation.txt\nvfilter=Scanlines - Adaptive/SLA_Dk_030_Br_080.txt\n' > "$S/presets/My Scanlines.ini"
printf 'hfilter=Missing/nothing.txt\n' > "$S/presets/General Hardware/Broken.ini"
printf '[MiSTer]\r\nvideo_mode=8\r\nfb_terminal=0\r\n\r\n[SNES]\r\nvsync_adjust=1\r\n\r\n[NES]\r\nvideo_mode=0\r\n' > "$S/MiSTer.ini"
echo "x" > "$S/config/SNES_scaler.cfg"
echo "x" > "$S/config/SNES_gamma.cfg"

run() { SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$S" --fast --keys "$1" > "$T/run.log" 2>&1 || true; }
OPEN="wait,wait,down,right,a,wait,right,down,down,down,down,down,down,down,a,wait"
# Overview, then the first system's picker on CRT TV (4th look), A to use it.
run "$OPEN,shot:$T/overview.bmp,down,a,wait,down,down,down,down,shot:$T/picker.bmp,a,wait,shot:$T/after.bmp"
[ -f "$T/overview.bmp" ] || fail "no Filters screen"
grep -q "filters: CRT TV for" "$T/run.log" || fail "CRT TV wasn't applied"
SEC=$(grep -o "filters: CRT TV for [A-Za-z0-9_]*" "$T/run.log" | awk '{print $NF}')
grep -q "^\[$SEC\]" "$S/MiSTer.ini" || fail "no [$SEC] section in MiSTer.ini"
grep -q "preset_default=Spark/crt-tv.ini" "$S/MiSTer.ini" || fail "no preset_default line"
grep -q "MG Stripe" "$S/presets/Spark/crt-tv.ini" || fail "Spark's preset file wasn't written"
grep -q $'\r' "$S/MiSTer.ini" || fail "MiSTer.ini lost its CRLF line endings"
grep -q "fb_terminal=0" "$S/MiSTer.ini" || fail "MiSTer.ini lost a line"
[ -f "$S/spark/backup/MiSTer.ini" ] || fail "no backup of MiSTer.ini"
cp "$S/MiSTer.ini" "$T/ini1"
# Use for all systems (X) with Scanlines, from the same picker.
run "$OPEN,down,a,wait,up,x,wait"
grep -q "filters: Scanlines for .*SNES" "$T/run.log" || fail "Use for all systems didn't include SNES"
[ "$(grep -c '^\[SNES\]' "$S/MiSTer.ini")" = 1 ] || fail "a second [SNES] section was added"
[ ! -f "$S/config/SNES_scaler.cfg" ] && [ -f "$S/spark/backup/video/SNES_scaler.cfg" ] || fail "SNES's saved video settings weren't moved"
[ "$(grep -c 'preset_default=Spark/scanlines.ini' "$S/MiSTer.ini")" -ge 3 ] || fail "not every system got Scanlines"
grep -q "vsync_adjust=1" "$S/MiSTer.ini" || fail "SNES lost its own line"
# All systems row: MiSTer's own setting (the last look) takes the lines out and puts SNES's files back.
run "$OPEN,a,wait,up,up,up,a,wait,shot:$T/own.bmp"
grep -q "filters: MiSTer" "$T/run.log" || fail "MiSTer's own setting wasn't applied"
grep -q "preset_default" "$S/MiSTer.ini" && fail "preset_default lines are left"
[ -f "$S/config/SNES_scaler.cfg" ] || fail "SNES's saved video settings weren't put back"
# A preset that needs missing files says so instead of being used.
run "$OPEN,down,a,wait,up,up,a,wait,shot:$T/broken.bmp"
grep -q "filters:" "$T/run.log" && fail "a look with missing files was applied"
# A card without MiSTer.ini: Spark starts one with only its own lines.
rm "$S/MiSTer.ini"
run "$OPEN,down,a,wait,down,down,down,down,a,wait"
grep -q "no MiSTer.ini on the card, starting one" "$T/run.log" || fail "didn't say it started a MiSTer.ini"
grep -q "preset_default=Spark/" "$S/MiSTer.ini" || fail "no MiSTer.ini was started"
grep -q "Couldn" "$T/run.log" && fail "showed an error"
echo "filters: ok"
[ -n "${SHOTS:-}" ] && cp "$T"/*.bmp "$SHOTS"/ || true
