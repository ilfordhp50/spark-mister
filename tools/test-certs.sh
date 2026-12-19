#!/usr/bin/env bash
# Certificates: with spark/cacert.pem every curl gets --cacert and never -k;
# without it, updates, ScreenScraper and TheGamesDB (which carry passwords or
# keys, or decide what gets installed) are never retried without the check.
#   tools/test-certs.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }

# A curl that logs its arguments and always says "bad certificate" (60).
mkdir -p "$T/bin"
cat > "$T/bin/curl" <<'C'
#!/bin/sh
echo "$*" >> "$CURL_LOG"
exit 60
C
chmod +x "$T/bin/curl"
export PATH="$T/bin:$PATH" CURL_LOG="$T/curl.log" SPARK_WEB_PORT=0
export SPARK_UPDATE_BASE=https://updates.invalid/db SPARK_SS_BASE=https://ss.invalid/api2 \
       SPARK_TGDB_BASE=https://tgdb.invalid SPARK_ART_BASE=https://art.invalid SPARK_META_BASE=https://meta.invalid
nav="right,down,a,down,down,down,down,down,down,a"   # Settings > System > Updates

setup() {
    rm -rf "$T/sd" "$CURL_LOG"
    tools/make-fake-sd.sh "$T/sd" >/dev/null
    printf 'user=someone\npassword=secret\ndevid=d\ndevpassword=dp\n' > "$T/sd/spark/screenscraper.ini"
    printf 'apikey=abc123\n' > "$T/sd/spark/thegamesdb.ini"
    printf 'tgdb=on\n' > "$T/sd/spark/settings.ini"
}
run() { "$SPARK" --headless --root "$T/sd" --fast --keys "wait,wait,$nav,a,wait,wait,wait,wait" > "$T/run.log" 2>&1 || true; }

# No certificate list of Spark's own.
setup
run
grep -q "certificates: the system's own" "$T/run.log" || fail "no certificate line in the log"
grep -q "spark_version.json" "$CURL_LOG" || fail "update check didn't run"
grep -q "ssuserInfos" "$CURL_LOG" || fail "ScreenScraper sign-in didn't run"
grep -q "apikey=abc123" "$CURL_LOG" || fail "TheGamesDB didn't run"
if grep -E "spark_version.json|spark_db.json|ss.invalid|apikey=" "$CURL_LOG" | grep -qE "(^| )-k( |$)"; then
    fail "a request with a password, key or update went without the certificate check: $(grep -E ' -k( |$)' "$CURL_LOG" | head -3)"
fi
grep -q "check GitHub.*certificate" "$T/run.log" || fail "no clear message about the certificate"

# With spark/cacert.pem: every request uses it, none skips the check.
setup
echo "-----BEGIN CERTIFICATE-----" > "$T/sd/spark/cacert.pem"
run
grep -q "certificates: spark/cacert.pem" "$T/run.log" || fail "cacert.pem not picked up"
n=$(wc -l < "$CURL_LOG")
[ "$n" -gt 0 ] || fail "no requests"
[ "$(grep -c -- "--cacert $T/sd/spark/cacert.pem" "$CURL_LOG")" = "$n" ] || fail "a request without --cacert: $(grep -v -- --cacert "$CURL_LOG" | head -3)"
grep -qE "(^| )-k( |$)" "$CURL_LOG" && fail "-k used despite cacert.pem"
echo "certs: ok"
