#!/usr/bin/env bash
# The upload page: PIN, status, sorting uploads into folders, asking when
# unsure, BIOS files, the ScreenScraper account, and the rescan afterwards.
#   tools/test-web.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
trap 'kill $PID 2>/dev/null || true; rm -rf "$T"' EXIT
tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark"
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
keys=$(printf 'wait,%.0s' $(seq 40))wait
SPARK_WEB_PORT=$PORT SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --keys "$keys" > "$T/spark.log" 2>&1 &
PID=$!
U="http://127.0.0.1:$PORT"
for _ in $(seq 50); do curl -s -o /dev/null "$U/" && break; sleep 0.2; done
fail() { echo "FAIL: $*"; cat "$T/spark.log" | tail -20; exit 1; }
api() { curl -s -H "X-Spark-Pin: 4321" "$@"; }
up() { curl -s -H "X-Spark-Pin: 4321" -H "X-Spark-Name: $(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$2")" --data-binary "@$1" "$U/api/upload"; }

curl -s "$U/" | grep -q "<title>Spark</title>" || fail "page not served"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/status")" = 401 ] || fail "status without PIN"
[ "$(curl -s -o /dev/null -w '%{http_code}' -H 'X-Spark-Pin: 1111' "$U/api/status")" = 401 ] || fail "wrong PIN accepted"
api "$U/api/status" | grep -q '"bios":\[' || fail "status"
count() { api "$U/api/status" | python3 -c 'import json,sys;print(json.load(sys.stdin)["spark"].get("games",0))'; }
for _ in $(seq 40); do before=$(count); [ "$before" -gt 0 ] && break; sleep 0.3; done

head -c 524288 /dev/zero > "$T/game.sfc"
up "$T/game.sfc" "Super Test (USA).sfc" | grep -q '"placed":"games/SNES/Super Test (USA).sfc"' || fail "sfc not placed"
test -s "$T/sd/games/SNES/Super Test (USA).sfc" || fail "sfc not on card"

up "$T/game.sfc" "../../evil.sfc" | grep -q '"placed":"games/SNES/evil.sfc"' || fail "path in name not removed"

head -c 4096 /dev/urandom > "$T/mystery.bin"
r=$(up "$T/mystery.bin" "Mystery (USA).bin")
echo "$r" | grep -q '"ask":true' || fail "unknown .bin not asked: $r"
tok=$(echo "$r" | python3 -c 'import json,sys;print(json.load(sys.stdin)["token"])')
api --data "{\"token\":\"$tok\",\"system\":\"Atari2600\"}" "$U/api/place" | grep -q 'games/ATARI2600/Mystery (USA).a26' || fail "place as Atari 2600"

head -c 524288 /dev/urandom > "$T/bios"
up "$T/bios" "boot.rom" | grep -q '"placed":"games/PSX/boot.rom"' || fail "PSX BIOS"
api "$U/api/status" | python3 -c '
import json,sys
b=[x for x in json.load(sys.stdin)["bios"] if x["system"]=="PlayStation"][0]
sys.exit(0 if b["present"] else 1)' || fail "PSX BIOS not seen"

mkdir -p "$T/z" && head -c 1000 /dev/urandom > "$T/z/Pocket Game (USA).gba" && (cd "$T/z" && python3 -c 'import zipfile;z=zipfile.ZipFile("g.zip","w");z.write("Pocket Game (USA).gba");z.close()')
up "$T/z/g.zip" "Pocket Game (USA).zip" | grep -q '"placed":"games/GBA/Pocket Game (USA).zip"' || fail "zip with a .gba"

printf 'NOT A CD' > "$T/track.bin"
printf 'FILE "Disc Game (USA) (Track 2).bin" BINARY\n' > "$T/disc.cue"
up "$T/disc.cue" "Disc Game (USA).cue" | grep -q 'games/PSX' || fail "cue"
up "$T/track.bin" "Disc Game (USA) (Track 2).bin" | grep -q 'games/PSX' || fail "cue track"

api --data '{"user":"player","password":"pw"}' "$U/api/screenscraper" | grep -q '"ok":true' || fail "account"
grep -q '^user=player' "$T/sd/spark/screenscraper.ini" || fail "account not saved"

for _ in $(seq 30); do
    after=$(count)
    [ "$after" -ge $((before + 5)) ] && break
    sleep 0.5
done
[ "$after" -ge $((before + 5)) ] || fail "library not rescanned ($before -> $after)"
# Removing games: only listed games; a .cue goes with its tracks (and its
# folder when empty), a game in a zip takes the zip, box art goes too.
C="games/PSX/Castlevania - Symphony of the Night (USA)"
printf 'FILE "Castlevania - Symphony of the Night (USA).bin" BINARY\n  TRACK 01 MODE2/2352\n' > "$T/sd/$C/Castlevania - Symphony of the Night (USA).cue"
mkdir -p "$T/sd/spark/boxart/PSX" && echo png > "$T/sd/spark/boxart/PSX/Castlevania - Symphony of the Night (USA).png"
api "$U/api/games" | grep -q 'Castlevania - Symphony of the Night (USA).cue' || fail "games list"
rm_() { api --data "{\"path\":$(python3 -c 'import json,sys;print(json.dumps(sys.argv[1]))' "$1")}" "$U/api/remove"; }
rm_ "games/PSX/boot.rom" | grep -q '"ok":false' || fail "removed a file that isn't a game"
rm_ "games/../spark/web.ini" | grep -q '"ok":false' || fail "path trick"
test -e "$T/sd/games/PSX/boot.rom" || fail "BIOS gone"
rm_ "$C/Castlevania - Symphony of the Night (USA).cue" | grep -q '"ok":true' || fail "remove cue game"
test -e "$T/sd/$C" && fail "cue game folder left behind"
test -e "$T/sd/spark/boxart/PSX/Castlevania - Symphony of the Night (USA).png" && fail "box art left behind"
z=$(api "$U/api/games" | python3 -c 'import json,sys;print([g["p"] for g in json.load(sys.stdin)["games"] if "Homebrew.zip/" in g["p"]][0])')
rm_ "$z" | grep -q '"removed":\["games/NES/Homebrew.zip"\]' || fail "game in a zip"
test -e "$T/sd/games/NES/Homebrew.zip" && fail "zip still there"
test -e "$T/sd/games/NES/Mega Man 2 (USA).nes" || fail "another game was removed"
r=$(api --data '{"paths":["games/SNES/F-Zero (USA).sfc","games/SNES/Mega Man X (USA).sfc","games/SNES/nope.sfc"]}' "$U/api/remove")
echo "$r" | python3 -c '
import json,sys
r=json.load(sys.stdin)
assert r["ok"] and len(r["removed"])==2 and len(r["failed"])==1, r' || fail "bulk remove: $r"
test -e "$T/sd/games/SNES/F-Zero (USA).sfc" && fail "bulk remove left a game"
for _ in $(seq 30); do n=$(count); [ "$n" -le $((after - 4)) ] && break; sleep 0.5; done
[ "$n" -le $((after - 4)) ] || fail "library not rescanned after removing ($after -> $n)"
grep -q "secret\|password=pw" "$T/spark.log" && fail "password in the log"
echo "web: passed ($before -> $after games)"
