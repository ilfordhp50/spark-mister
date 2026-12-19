#!/usr/bin/env bash
# Settings > Updates against a pretend release (tools/make-db.py output
# served locally): finds 9.9.9, installs it with every file's md5 checked,
# refuses a tampered file, and Update with update_all edits downloader.ini.
#   tools/test-updates.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
trap 'kill $HTTP 2>/dev/null || true; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }

mkdir -p "$T/stage/spark/licenses" "$T/stage/Scripts"
echo "new spark binary" > "$T/stage/spark/spark"
echo "new readme" > "$T/stage/spark/README.txt"
echo "license" > "$T/stage/spark/licenses/X.txt"
echo "new script" > "$T/stage/Scripts/spark.sh"
python3 tools/make-db.py "$T/stage" 9.9.9 "http://127.0.0.1:$PORT/assets" "$T/rel" --notes "Better box art." >/dev/null
(cd "$T/rel" && exec python3 -m http.server "$PORT" --bind 127.0.0.1) >/dev/null 2>&1 &
HTTP=$!
sleep 1

tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark" "$T/sd/Scripts"
echo "old script" > "$T/sd/Scripts/spark.sh"
printf '[distribution_mister]\ndb_url = https://example.invalid/db.json.zip\n' > "$T/sd/downloader.ini"
export SPARK_UPDATE_BASE="http://127.0.0.1:$PORT/db" SPARK_ART_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=0
nav="right,down,a,down,down,down,down,down,down,a"   # Settings > System > Updates

# A tampered file: nothing may change.
cp "$T/rel/assets/spark--README.txt" "$T/good"
echo "evil" > "$T/rel/assets/spark--README.txt"
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,wait,$nav,a,wait,wait,a,a,wait,wait,wait" > "$T/run.log" 2>&1 || true
grep -q "newest release is 9.9.9" "$T/run.log" || fail "didn't find 9.9.9"
grep -q "didn't check out" "$T/run.log" || fail "tampered file not refused"
grep -q "old script" "$T/sd/Scripts/spark.sh" || fail "files changed after a failed update"
ls "$T/sd/spark/"*.new "$T/sd/Scripts/"*.new 2>/dev/null && fail ".new files left behind"

# The real thing.
cp "$T/good" "$T/rel/assets/spark--README.txt"
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,wait,$nav,a,wait,wait,a,a,wait,wait,wait,b" > "$T/run.log" 2>&1 || true
grep -q "installed 9.9.9" "$T/run.log" || fail "not installed"
grep -q "new script" "$T/sd/Scripts/spark.sh" || fail "script not updated"
grep -q "new spark binary" "$T/sd/spark/spark" || fail "binary not updated"
test -s "$T/sd/spark/licenses/X.txt" || fail "licenses folder"

# Test builds: Update with > Test builds checks db-test instead.
echo "test build binary" > "$T/stage/spark/spark"
python3 tools/make-db.py "$T/stage" 0.2.0-test.5 "http://127.0.0.1:$PORT/test/assets" "$T/rel/test" --notes "Hide systems." >/dev/null
SPARK_UPDATE_TEST_BASE="http://127.0.0.1:$PORT/test/db" SPARK_UPDATE_CURRENT=0.2.0 \
    "$SPARK" --headless --root "$T/sd" --fast --keys "wait,wait,$nav,down,a,a,up,wait,wait,a,a,wait,wait,wait,b" > "$T/run.log" 2>&1 || true
grep -q "update_channel=test" "$T/sd/spark/settings.ini" || fail "test builds setting not saved"
grep -q "newest test build is 0.2.0-test.5" "$T/run.log" || fail "didn't find the test build"
grep -q "installed 0.2.0-test.5" "$T/run.log" || fail "test build not installed"
grep -q "test build binary" "$T/sd/spark/spark" || fail "test binary not installed"
# Back to releases: the release is offered even though it's older.
echo "release binary" > "$T/stage/spark/spark"
python3 tools/make-db.py "$T/stage" 0.2.0 "http://127.0.0.1:$PORT/back/assets" "$T/rel/back" >/dev/null
SPARK_UPDATE_BASE="http://127.0.0.1:$PORT/back/db" SPARK_UPDATE_CURRENT=0.2.0-test.5 \
    "$SPARK" --headless --root "$T/sd" --fast --keys "wait,wait,$nav,down,a,a,up,wait,wait,a,a,wait,wait,wait,b" > "$T/run.log" 2>&1 || true
grep -q "update_channel=release" "$T/sd/spark/settings.ini" || fail "releases setting not saved"
grep -q "newest release is 0.2.0, this is 0.2.0-test.5" "$T/run.log" || fail "release not checked"
grep -q "installed 0.2.0" "$T/run.log" || fail "didn't go back to the release"
grep -q "release binary" "$T/sd/spark/spark" || fail "release binary not installed"

# Update with update_all: on, then off; the other database stays.
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,$nav,down,down,a" > "$T/run.log" 2>&1 || true
grep -q '^\[spark_mister\]' "$T/sd/downloader.ini" || fail "not added to downloader.ini"
grep -q 'db_url = https://raw.githubusercontent.com/ilfordhp50/spark-mister/db/spark_db.json' "$T/sd/downloader.ini" || fail "db_url"
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,$nav,down,down,a" > "$T/run.log" 2>&1 || true
grep -q 'spark_mister' "$T/sd/downloader.ini" && fail "not removed from downloader.ini"
grep -q '^\[distribution_mister\]' "$T/sd/downloader.ini" || fail "other database lost"
# Uninstall: B on the question keeps everything; A removes Spark only.
echo "other" > "$T/sd/Scripts/update_all.sh"
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,$nav,down,down,down,down,down,down,down,a,b" > "$T/run.log" 2>&1 || true
test -d "$T/sd/spark" || fail "B on the question uninstalled"
"$SPARK" --headless --root "$T/sd" --fast --keys "wait,$nav,down,down,down,down,down,down,down,a,a" > "$T/run.log" 2>&1 || true
test -e "$T/sd/spark" && fail "spark folder still there"
test -e "$T/sd/Scripts/spark.sh" && fail "Scripts/spark.sh still there"
test -s "$T/sd/Scripts/update_all.sh" || fail "another script was removed"
test -d "$T/sd/games/SNES" || fail "games removed"
echo "updates: passed"
