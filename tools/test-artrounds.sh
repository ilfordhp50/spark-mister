#!/usr/bin/env bash
# Box art rounds that finish: when ScreenScraper says it's busy (429),
# Spark waits and asks again instead of stopping for the night; the round is
# then marked as finished; and "Find missing box art" only asks about games
# still without box art, not every game again.
#   tools/test-artrounds.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
python3 tools/ss-mock.py "$PORT" "$T/busy" 2>"$T/mock.log" &
MOCK=$!
trap 'kill $MOCK 2>/dev/null; rm -rf "$T"' EXIT
sleep 1
fail() { echo "FAIL: $*"; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark"
printf 'user=player\npassword=secret\ndevid=dev\ndevpassword=devsecret\n' > "$T/sd/spark/screenscraper.ini"
export SPARK_ART_BASE="http://127.0.0.1:$PORT/libretro" SPARK_SS_BASE="http://127.0.0.1:$PORT/api2" SPARK_SS_WAIT=1
wait5="wait,wait,wait,wait,wait,wait,wait,wait"

# 1. Busy once, part-way through: Spark waits, asks again, and finishes.
touch "$T/busy"
"$SPARK" --headless --root "$T/sd" --fast --keys "$wait5,$wait5" > "$T/1.log" 2>&1 || true
grep -q "mock: busy" "$T/mock.log" || fail "the pretend ScreenScraper was never busy"
grep -q "trying again in" "$T/1.log" || fail "didn't wait after ScreenScraper was busy"
for f in "NES/Duck Tales (USA)" "Atari2600/Pitfall! (USA)" "SNES/Chrono Trigger (USA)"; do
    test -s "$T/sd/spark/boxart/$f.png" || fail "no picture for $f after the wait"
done
grep -q "finished; every game has been checked" "$T/1.log" || fail "round not marked as finished"
head -n 1 "$T/sd/spark/boxart/last-round.txt" | grep -q '^[0-9]\{9,\}$' || fail "last-round.txt has no time"
[ -z "$(sed -n 2p "$T/sd/spark/boxart/last-round.txt")" ] || fail "round marked as stopped early"

# 2. Find missing box art (Settings > Appearance > Find missing box art):
# games that have box art aren't asked about again.
before=$(grep -c "mock: /api2/jeuInfos.php Duck Tales" "$T/mock.log" || true)
"$SPARK" --headless --root "$T/sd" --fast \
    --keys "$wait5,down,right,a,right,down,down,down,down,down,down,down,down,down,down,a,$wait5" > "$T/2.log" 2>&1 || true
grep -q "looking again for box art" "$T/2.log" || fail "Find missing box art wasn't pressed"
after=$(grep -c "mock: /api2/jeuInfos.php Duck Tales" "$T/mock.log" || true)
[ "$before" = "$after" ] || fail "Duck Tales (has box art) was asked about again ($before then $after)"
grep -q "SNES/Chrono Trigger (USA)" "$T/sd/spark/boxart/cart-tried.txt" || fail "cartridge checks were forgotten"
# ...but games without box art are asked again.
c1=$(grep -c "mock: /api2/jeuInfos.php Castlevania" "$T/mock.log" || true)
[ "$c1" -ge 2 ] || fail "Castlevania (no box art) wasn't asked about again ($c1)"
echo "artrounds: passed"
