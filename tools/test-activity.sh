#!/usr/bin/env bash
# Play history: a game played from Spark is recorded, a session left open by
# a power cut is finished at the next start, and the upload page serves it.
#   tools/test-activity.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'kill $PID 2>/dev/null || true; rm -rf "$T"' EXIT
PID=
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark"
H="$T/sd/spark/activity.tsv"

# 1. Play the first game (the headless "core" runs for about a second).
SPARK_MIN_SESSION=0 SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --fast \
  --keys "wait,a,a,wait,wait,wait,wait,wait,wait,b" > "$T/run.log" 2>&1 || true
grep -q "spark: activity: played" "$T/run.log" || fail "no session recorded"
n=$(grep -vc '^#' "$H")
[ "$n" = 1 ] || fail "expected 1 session, got $n"
IFS=$'\t' read -r start secs sys path title < <(grep -v '^#' "$H")
[ "$sys" = Atari2600 ] || [ -n "$sys" ] || fail "no system"
case "$path" in games/*) ;; *) fail "path not relative: $path" ;; esac
[ $(( $(date +%s) - start )) -lt 120 ] || fail "start time off: $start"

# 2. Too short to count with the normal minimum (10 s).
SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --fast \
  --keys "wait,a,a,wait,wait,wait,wait,wait,wait,b" > "$T/run.log" 2>&1 || true
[ "$(grep -vc '^#' "$H")" = 1 ] || fail "a 1-second session was counted"

# 3. Switched off mid-game: the open session is finished at the next start.
printf '%s\t%s\t%s\t%s\t%s\n' "$(( $(date +%s) - 900 ))" 840 SNES "games/SNES/EarthBound (USA).sfc" EarthBound \
  > "$T/sd/spark/activity.open"
SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --fast --keys "wait" > "$T/run.log" 2>&1 || true
grep -q "EarthBound" "$H" || fail "open session not finished"
test -e "$T/sd/spark/activity.open" && fail "activity.open left behind"

# 4. The upload page serves it.
PORT=$((20000 + RANDOM % 20000))
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
keys=$(printf 'wait,%.0s' $(seq 30))wait
SPARK_WEB_PORT=$PORT SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --keys "$keys" > "$T/run.log" 2>&1 &
PID=$!
for _ in $(seq 50); do curl -s -o /dev/null "http://127.0.0.1:$PORT/" && break; sleep 0.2; done
sleep 1
curl -s -H "X-Spark-Pin: 4321" "http://127.0.0.1:$PORT/api/activity" | python3 -c '
import json,sys
a=json.load(sys.stdin)["activity"]
assert len(a["sessions"])==2, a["sessions"]
assert any(s[4]=="EarthBound" and s[1]==840 for s in a["sessions"])
assert a["systems"]["SNES"]["name"]=="Super Nintendo"' || fail "/api/activity"
echo "activity: passed"
