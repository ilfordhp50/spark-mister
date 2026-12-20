#!/usr/bin/env bash
# Saves: Spark finds a game's own save and its save states (saves/ and
# savestates/ on the card), shows them, and "Jump back in" starts the game
# and then loads the state (the pretend MiSTer prints "load state: slot N").
#   tools/test-saves.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
G="$T/sd/games"
mkdir -p "$T/sd/saves/SNES" "$T/sd/savestates/SNES" "$T/sd/savestates/GBA" "$T/sd/saves/NES" "$T/sd/spark"
printf x > "$T/sd/saves/SNES/Chrono Trigger (USA).sav"
printf x > "$T/sd/savestates/SNES/Chrono Trigger (USA)_1.ss"
printf x > "$T/sd/savestates/SNES/Chrono Trigger (USA)_2.ss"
touch -d "2026-12-16 20:10" "$T/sd/savestates/SNES/Chrono Trigger (USA)_1.ss"   # slot 2 is the newest
printf x > "$T/sd/savestates/GBA/Metroid Fusion (USA)_3.ss"
printf x > "$T/sd/saves/NES/The Legend of Zelda (USA).sav"
printf 'SNES\t%s\nNES\t%s\nGBA\t%s\n' "$G/SNES/Chrono Trigger (USA).sfc" "$G/NES/The Legend of Zelda (USA).nes" \
    "$G/GBA/Metroid Fusion (USA).gba" > "$T/sd/spark/recent.txt"
export SPARK_ART_BASE="http://127.0.0.1:1" SPARK_STATE_DELAY_MS=100
w="wait,wait,wait,wait"

# 1. Home, Continue playing: X on Chrono Trigger jumps back to its newest state (slot 2).
"$SPARK" --headless --root "$T/sd" --fast --keys "$w,x,$w,$w,$w" > "$T/1.log" 2>&1 || true
grep -q "launch: load_core" "$T/1.log" || fail "X didn't start the game"
grep -q "load state: slot 2" "$T/1.log" || fail "the newest state (slot 2) wasn't loaded"
grep -q "loading save state 2: key pressed" "$T/sd/spark/launch.log" || fail "launch.log doesn't say the state was loaded"

# 2. Details: Left picks state 1; A starts the game and loads it.
"$SPARK" --headless --root "$T/sd" --fast --keys "$w,y,wait,left,a,$w,$w,$w" > "$T/2.log" 2>&1 || true
grep -q "load state: slot 1" "$T/2.log" || fail "picking state 1 on the details screen didn't load it"

# 3. Details: Left twice picks Play: no state is loaded.
"$SPARK" --headless --root "$T/sd" --fast --keys "$w,y,wait,left,left,a,$w,$w,$w" > "$T/3.log" 2>&1 || true
grep -q "launch: load_core" "$T/3.log" || fail "Play didn't start the game"
grep -q "load state:" "$T/3.log" && fail "Play loaded a state"

# 4. A game with only its own save (Zelda): X does nothing; A plays without a state.
"$SPARK" --headless --root "$T/sd" --fast --keys "$w,right,x,$w" > "$T/4.log" 2>&1 || true
grep -q "launch: load_core" "$T/4.log" && fail "X started a game without save states"
"$SPARK" --headless --root "$T/sd" --fast --keys "$w,right,a,$w,$w,$w" > "$T/5.log" 2>&1 || true
grep -q "launch: load_core" "$T/5.log" || fail "A didn't start Zelda"
grep -q "load state:" "$T/5.log" && fail "a state was loaded for a game without one"
echo "saves: passed"
