#!/usr/bin/env bash
# The upload page PIN: new PINs have 6 digits, an old 4-digit one Spark made
# itself becomes 6, one typed by hand stays, and wrong guesses lock out only
# the device making them.
#   tools/test-pin.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
PID=
trap 'kill $PID 2>/dev/null || true; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
keys=$(printf 'wait,%.0s' $(seq 40))wait
start() {
    SPARK_WEB_PORT=$PORT SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
        "$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/run.log" 2>&1 &
    PID=$!
    for _ in $(seq 50); do curl -s -o /dev/null "http://127.0.0.1:$PORT/" && return; sleep 0.2; done
    fail "upload page didn't start"
}
stop() { kill $PID 2>/dev/null || true; wait $PID 2>/dev/null || true; PID=; }
pin() { sed -n 's/^pin=//p' "$T/sd/spark/web.ini"; }
code() { curl -s -o /dev/null -w '%{http_code}' --interface "$1" -H "X-Spark-Pin: $2" "http://127.0.0.1:$PORT/api/status"; }

tools/make-fake-sd.sh "$T/sd" >/dev/null

# No web.ini: a new 6-digit PIN.
start; stop
[[ "$(pin)" =~ ^[0-9]{6}$ ]] || fail "new PIN isn't 6 digits: $(pin)"

# An old 4-digit PIN Spark wrote itself: becomes 6 digits.
printf "# PIN for Spark's upload page. Delete this file for a new one.\npin=1234\n" > "$T/sd/spark/web.ini"
start; stop
[[ "$(pin)" =~ ^[0-9]{6}$ ]] || fail "old 4-digit PIN not replaced: $(pin)"
grep -q "new 6-digit PIN" "$T/run.log" || fail "no log line about the new PIN"

# One typed by hand: kept.
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
start
[ "$(pin)" = 4321 ] || fail "hand-set PIN changed: $(pin)"
[ "$(code 127.0.0.1 4321)" = 200 ] || fail "right PIN refused"

# Ten wrong guesses from one device: that device is locked out, even with the
# right PIN; another device still gets in.
for i in $(seq 10); do c=$(code 127.0.0.2 0000); [ "$c" = 401 ] || fail "wrong PIN $i: $c"; done
[ "$(code 127.0.0.2 4321)" = 429 ] || fail "guessing device not locked out"
[ "$(code 127.0.0.1 4321)" = 200 ] || fail "other device locked out too"
grep -q "too many wrong PINs from 127.0.0.2; locked for 1 min" "$T/run.log" || fail "no lockout line in the log"
stop
echo "pin: ok"
