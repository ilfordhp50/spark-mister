#!/usr/bin/env bash
# Box art from a pretend ScreenScraper (tools/ss-mock.py): a wrong password
# shows "Login failed", the right one signs in and downloads the games the
# libretro collection (here: always 404) doesn't have.
#   tools/test-screenscraper.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
python3 tools/ss-mock.py "$PORT" 2>"$T/mock.log" &
MOCK=$!
trap 'kill $MOCK 2>/dev/null; rm -rf "$T"' EXIT
sleep 1
tools/make-fake-sd.sh "$T/sd" >/dev/null
printf '<misterromdescription>\n  <setname>galaga</setname>\n</misterromdescription>\n' > "$T/sd/_Arcade/Galaga (Namco rev. B).mra"
mkdir -p "$T/sd/spark"
export SPARK_ART_BASE="http://127.0.0.1:$PORT/libretro" SPARK_SS_BASE="http://127.0.0.1:$PORT/api2"
keys="wait,wait,wait,wait,wait,right,down,a,down,down,down,a,down"   # Settings > Network > ScreenScraper
fail() { echo "FAIL: $*"; exit 1; }

printf 'user=player\npassword=wrong\ndevid=dev\ndevpassword=devsecret\n' > "$T/sd/spark/screenscraper.ini"
"$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/1.log" 2>&1 || true
grep -q "screenscraper: login answer 403" "$T/1.log" || fail "wrong password not refused"
grep -q "secret" "$T/1.log" && fail "a password got into the log"

printf 'user=player\npassword=secret\ndevid=dev\ndevpassword=devsecret\n' > "$T/sd/spark/screenscraper.ini"
mkdir -p "$T/sd/spark/boxart/SNES"   # as if libretro had given Chrono Trigger's box already
curl -s -o "$T/sd/spark/boxart/SNES/Chrono Trigger (USA).png" "http://127.0.0.1:$PORT/media/box"
"$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/2.log" 2>&1 || true
grep -q "signed in as player" "$T/2.log" || fail "didn't sign in"
for f in "Arcade/Galaga (Namco rev. B)" "NES/Duck Tales (USA)" "Atari2600/Pitfall! (USA)"; do
    test -s "$T/sd/spark/boxart/$f.png" || fail "no picture for $f"
done
grep -q "/media/us" "$T/mock.log" || fail "didn't pick the USA box"
grep -q "NES/Duck Tales (USA)	screenscraper" "$T/sd/spark/boxart/sources.txt" || fail "where the box art came from wasn't kept"
grep -q "Castlevania (USA)" "$T/sd/spark/boxart/screenscraper-not-found.txt" || fail "not-found list not kept"
# Real cartridge pictures: the photo, else the label scan, saved beside the box.
test -s "$T/sd/spark/boxart/NES/carts/Duck Tales (USA).png" || fail "no cartridge photo for Duck Tales"
test -s "$T/sd/spark/boxart/Atari2600/labels/Pitfall! (USA).png" || fail "no label scan for Pitfall!"
test -e "$T/sd/spark/boxart/Arcade/carts/Galaga (Namco rev. B).png" && fail "a cartridge picture for an arcade game"
# A game that already had its box (from libretro) asks ScreenScraper once for its cartridge.
grep -q "SNES/Chrono Trigger (USA)" "$T/sd/spark/boxart/cart-tried.txt" || fail "Chrono Trigger not asked about"
test -s "$T/sd/spark/boxart/SNES/carts/Chrono Trigger (USA).png" || fail "no cartridge photo for Chrono Trigger"
n=$(grep -c "mock: /api2/jeuInfos.php Chrono" "$T/mock.log" || true)
"$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/3.log" 2>&1 || true
m=$(grep -c "mock: /api2/jeuInfos.php Chrono" "$T/mock.log" || true)
[ "$n" = "$m" ] || fail "asked about Chrono Trigger's cartridge again ($n then $m)"
# Sources: libretro off swaps its covers for ScreenScraper's, and keeps the
# ones ScreenScraper doesn't have.
curl -s -o "$T/sd/spark/boxart/SNES/Super Mario World (USA).png" "http://127.0.0.1:$PORT/media/box"
printf 'NES/Duck Tales (USA)\tlibretro\n' >> "$T/sd/spark/boxart/sources.txt"   # as if libretro had given it
printf 'SNES/Chrono Trigger (USA)\tlibretro\n' >> "$T/sd/spark/boxart/sources.txt"
cp "$T/sd/spark/boxart/SNES/Super Mario World (USA).png" "$T/smw-before.png"
echo "art_libretro=off" >> "$T/sd/spark/settings.ini"
"$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/4.log" 2>&1 || true
grep -q "replacing .* of its covers" "$T/4.log" || fail "libretro off didn't start replacing covers"
tail -n 5 "$T/sd/spark/boxart/sources.txt" | grep -q "NES/Duck Tales (USA)	screenscraper" || fail "Duck Tales' cover not replaced"
cmp -s "$T/smw-before.png" "$T/sd/spark/boxart/SNES/Super Mario World (USA).png" || fail "a cover ScreenScraper doesn't have was lost"
echo "screenscraper: passed"
