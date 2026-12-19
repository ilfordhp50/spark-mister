#!/usr/bin/env bash
# Games on more than one disc: listed once, Spark asks which disc, starts that
# one, and remembers it for next time.
#   tools/test-discs.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
printf 'systems_view=list\n' > "$T/sd/spark/settings.ini"
export SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=0
# Home > Systems > PlayStation (9th) > Final Fantasy VII (3rd) > disc picker.
to_ff7="wait,wait,right,a,wait,down,down,down,down,down,down,down,down,a,wait,down,down,a,wait"

# Listed once, as "Final Fantasy VII", with the disc picker on disc 1.
"$SPARK" --headless --root "$T/sd" --fast --keys "$to_ff7,shot:$T/pick.bmp" > "$T/run.log" 2>&1 || true
grep -q 'Final Fantasy VII' "$T/sd/spark/games.cache" || fail "not in the cache"
[ "$(grep -c 'Final Fantasy VII' "$T/sd/spark/games.cache")" = 1 ] || fail "listed more than once"
grep -q "(Disc 2).chd" "$T/sd/spark/games.cache" || fail "disc 2 not kept with the game"

# Disc 2 starts disc 2, and is remembered.
"$SPARK" --headless --root "$T/sd" --fast --keys "$to_ff7,down,a,wait,wait,wait" > "$T/run.log" 2>&1 || true
grep -q "Final Fantasy VII: disc 2 of 3" "$T/run.log" || fail "disc 2 not started"
mgl=$(grep -o 'load_core .*' "$T/run.log" | head -1 | cut -d' ' -f2-)
grep -q "Final Fantasy VII (USA) (Disc 2).chd" "$mgl" || fail "launch file isn't disc 2: $(cat "$mgl")"
grep -q "(Disc 1).chd	1" "$T/sd/spark/discs.txt" || fail "disc 2 not remembered: $(cat "$T/sd/spark/discs.txt")"

# Next time the picker starts on disc 2, so A plays it again. (Without the
# Continue playing row, so the way there is the same.)
printf '' > "$T/sd/spark/recent.txt"
"$SPARK" --headless --root "$T/sd" --fast --keys "$to_ff7,a,wait,wait,wait" > "$T/run.log" 2>&1 || true
grep -q "Final Fantasy VII: disc 2 of 3" "$T/run.log" || fail "picker didn't start on the last disc"
echo "discs: passed"
