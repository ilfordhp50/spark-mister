#!/usr/bin/env bash
# Spark's log: the time on each line, the header, the status line, a fresh
# spark.log past 1 MB (the old part kept as spark.log.old), and the upload
# page's log viewer and download.
#   tools/test-log.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
PID=
trap 'kill $PID 2>/dev/null || true; rm -rf "$T"' EXIT
tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark"
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
LOG="$T/sd/spark/spark.log"
fail() { echo "FAIL: $*"; tail -20 "$LOG"; exit 1; }

# Already past 1 MB: the first lines Spark writes start a fresh file.
python3 -c 'import sys; open(sys.argv[1],"w").write(("x" * 99 + "\n") * 11000)' "$LOG"
keys=$(printf 'wait,%.0s' $(seq 12))wait
SPARK_WEB_PORT=$PORT SPARK_STATUS_EVERY=2 SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
    "$SPARK" --headless --root "$T/sd" --fast --keys "$keys" 2>>"$LOG" &
PID=$!
U="http://127.0.0.1:$PORT"
for _ in $(seq 50); do curl -s -o /dev/null "$U/" && break; sleep 0.2; done
sleep 4

test -f "$LOG.old" || fail "no spark.log.old after passing 1 MB"
[ "$(stat -c %s "$LOG.old")" -gt 1000000 ] || fail "spark.log.old isn't the big one"
[ "$(stat -c %s "$LOG")" -lt 100000 ] || fail "spark.log didn't start again"
grep -q "log continued from spark.log.old" "$LOG" || fail "no note about the fresh log"
grep -qE '^\[[0-9]{2}:[0-9]{2}:[0-9]{2}\] spark: ---- Spark ' "$LOG" || fail "no header with the time"
grep -q "spark: settings: theme" "$LOG" || fail "no settings in the header"
grep -q "spark: screen 640x480; SD card .* GB free" "$LOG" || fail "no screen/SD line"
grep -qE "spark: status: .*memory [0-9]+ MB" "$LOG" || fail "no status line"
bad=$(grep -vcE '^(\[[^]]+\] |--- )' "$LOG" || true)
[ "$bad" = 0 ] || fail "$bad lines without the time"

curl -s -H "X-Spark-Pin: 4321" "$U/api/log" > "$T/tail.json"
python3 -c '
import json,sys
j=json.load(open(sys.argv[1]))
assert j["ok"] and any("---- Spark" in l for l in j["lines"]), "no header in /api/log"
' "$T/tail.json" || fail "/api/log"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/log")" = 401 ] || fail "/api/log without the PIN"
curl -s -D "$T/h" -o "$T/dl" "$U/api/log/download?pin=4321"
grep -qi 'filename="spark.log.txt"' "$T/h" || fail "download isn't an attachment"
grep -q "spark: settings: theme" "$T/dl" || fail "downloaded log"
curl -s -o "$T/dl-old" "$U/api/log/download?pin=4321&which=old"
[ "$(stat -c %s "$T/dl-old")" -gt 1000000 ] || fail "downloading the run before"
wait $PID || true
echo "log: passed"
