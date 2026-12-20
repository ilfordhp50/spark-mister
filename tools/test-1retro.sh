#!/bin/bash
# 1Retro cloud saves: install from 1Retro's database (a pretend one, on
# disk), link with a code, sync, background sync, a setting, sign out.
# Usage: tools/test-1retro.sh build/desktop/spark
set -eu
SPARK=$(realpath "$1")
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
"$HERE/make-fake-sd.sh" "$T/sd" >/dev/null
# A pretend 1Retro release: the fake tool, its Scripts entry, the database and the ini.
mkdir -p "$T/rel"
cp "$HERE/fake-1retro.sh" "$T/rel/1retro-mister"
printf '#!/bin/sh\nexec /media/fat/Scripts/1retro-mister menu\n' > "$T/rel/1retro.sh"
printf '[1retro]\ndb_url = https://example.invalid/db.json.zip\n' > "$T/rel/downloader_1retro.ini"
python3 - "$T/rel" <<'P'
import hashlib, json, sys, zipfile, os
d = sys.argv[1]
f = {}
for name, rel in (("1retro-mister", "Scripts/1retro-mister"), ("1retro.sh", "Scripts/1retro.sh")):
    b = open(os.path.join(d, name), "rb").read()
    f[rel] = {"url": "file://" + os.path.join(d, name), "hash": hashlib.md5(b).hexdigest(), "size": len(b)}
with zipfile.ZipFile(os.path.join(d, "db.json.zip"), "w") as z:
    z.writestr("db.json", json.dumps({"db_id": "1retro", "files": f}))
P
export SPARK_1RETRO_DB="file://$T/rel/db.json.zip"
apps="wait,wait,down,right,right,a,down,down,a,wait"
"$SPARK" --headless --root "$T/sd" --fast \
    --keys "$apps,a,wait,wait,wait,wait,wait,wait,wait,wait,wait,wait,shot:$T/linked.bmp,b,wait,wait,a,wait,wait,down,a,wait,shot:$T/activity.bmp,b,down,a,wait,wait,down,right,wait,wait,down,down,a,a,wait,wait,wait" \
    > "$T/run.log" 2>&1 || true
fail() { echo "1retro: $1"; cat "$T/run.log"; cat "$T/sd/1retro/calls.log" 2>/dev/null; exit 1; }
[ -x "$T/sd/Scripts/1retro-mister" ] || fail "the tool wasn't installed"
[ -f "$T/sd/Scripts/1retro.sh" ] || fail "the Scripts entry wasn't installed"
[ -f "$T/sd/downloader_1retro.ini" ] || fail "downloader_1retro.ini wasn't written"
grep -q "spark: 1retro: installed" "$T/run.log" || fail "no install line in the log"
grep -q "spark: 1retro: link code K7Q2 at https://device.1retro.com/D8X4M2QA (device D8X4M2QA)" "$T/run.log" || fail "the short code and the device ID got mixed up"
grep -rq "SECRET-TOKEN" "$T/run.log" "$T"/*.bmp 2>/dev/null && fail "the secret token leaked into the log"
grep -q "spark: 1retro: linked" "$T/run.log" || fail "never linked"
C="$T/sd/1retro/calls.log"
grep -q "^sync " "$C" || fail "no sync after linking"
grep -q "spark: 1retro: sync: Hashing local ROMs" "$T/run.log" || fail "1Retro's progress wasn't logged"
grep -q "spark: 1retro: sync done: 2 up, 1 down" "$T/run.log" || fail "the sync result wasn't logged"
[ "$(wc -l < "$T/sd/spark/1retro-activity.tsv" 2>/dev/null)" = 4 ] || fail "the sync's activity wasn't recorded"
grep -q "SaveStateDownloaded	savestates/SNES/Super Metroid (USA)_1.ss" "$T/sd/spark/1retro-activity.tsv" || fail "the save state wasn't recorded"
grep -q "^settings set watch_at_boot true" "$C" || fail "background sync wasn't turned on at boot after linking"
grep -q "^daemon start" "$C" || fail "the watcher wasn't started on leaving the screen"
grep -q "^refused" "$C" && fail "Spark asked 1Retro something while the watcher was running"
grep -q "paused background sync while the 1Retro screen is open" "$T/run.log" || fail "the watcher wasn't paused on opening the screen"
grep -q "^daemon stop" "$C" || fail "background sync wasn't turned off"
grep -q "^settings set screenshots on" "$C" || fail "Screenshots wasn't changed"
grep -q "^logout" "$C" || fail "didn't sign out"
[ ! -f "$T/sd/1retro/linked" ] || fail "still linked after signing out"
L="$T/sd/spark/1retro.log"
[ -f "$L" ] || fail "no 1Retro log"
grep -q "\] 1retro: installed" "$L" || fail "the 1Retro log doesn't say it installed"
grep -q "\] 1retro: sync done: 2 up, 1 down" "$L" || fail "the 1Retro log doesn't have the sync"
grep -q "\] 1retro: signed in, 23 saves" "$L" || fail "the 1Retro log doesn't say how things stand"
grep -q "pad \|games from the cache" "$L" && fail "the 1Retro log has Spark's other lines in it"
echo "1retro: ok"
