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
SPARK_WEB_PORT=$PORT SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --keys "$keys" > "$T/spark.log" 2>&1 &
PID=$!
U="http://127.0.0.1:$PORT"
for _ in $(seq 50); do curl -s -o /dev/null "$U/" && break; sleep 0.2; done
fail() { echo "FAIL: $*"; cat "$T/spark.log" | tail -20; exit 1; }
api() { curl -s -H "X-Spark-Pin: 4321" "$@"; }
up() { curl -s -H "X-Spark-Pin: 4321" -H "X-Spark-Name: $(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$2")" --data-binary "@$1" "$U/api/upload"; }

curl -s "$U/" > "$T/page.html"; grep -q "<title>Spark</title>" "$T/page.html" || fail "page not served"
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
# Pictures for the games grid: console pictures, and box art only for games in the list
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/console?pin=4321&id=SNES")" = 200 ] || fail "console picture"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/console?id=SNES")" = 401 ] || fail "console without PIN"
mkdir -p "$T/sd/spark/boxart/NES"
printf 'PNG' > "$T/sd/spark/boxart/NES/Mega Man 2 (USA).png"
[ "$(curl -s "$U/api/art?pin=4321&path=games%2FNES%2FMega%20Man%202%20(USA).nes")" = PNG ] || fail "box art"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/art?pin=4321&path=spark%2Fweb.ini")" = 404 ] || fail "art for a non-game"
# Network activity and speed test
sleep 2.2
api "$U/api/net" | python3 -c '
import json,sys
n=json.load(sys.stdin)
assert n["ok"] and "rx" in n and "tx" in n and isinstance(n["history"],list) and len(n["history"])>=1, n' || fail "net"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/net")" = 401 ] || fail "net without PIN"
[ "$(api "$U/api/speed?bytes=3000000" | wc -c)" = 3000000 ] || fail "speed down"
head -c 2000000 /dev/zero > "$T/blob"
api --data-binary "@$T/blob" "$U/api/speed" | grep -q '"bytes":2000000' || fail "speed up"
# Saves and save states
mkdir -p "$T/sd/saves/SNES" "$T/sd/savestates/SNES" "$T/sd/saves/PSX"
printf 'save-one' > "$T/sd/saves/SNES/EarthBound (USA).sav"
printf 'state-two-bytes' > "$T/sd/savestates/SNES/EarthBound (USA)_1.ss"
printf 'card' > "$T/sd/saves/PSX/Crash.sav"
api "$U/api/saves" | python3 -c '
import json,sys
p=sorted(f["path"] for f in json.load(sys.stdin)["files"])
assert p==["saves/PSX/Crash.sav","saves/SNES/EarthBound (USA).sav","savestates/SNES/EarthBound (USA)_1.ss"], p' || fail "saves list"
[ "$(curl -s "$U/api/file?pin=4321&path=saves%2FSNES%2FEarthBound%20(USA).sav")" = save-one ] || fail "save download"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/file?path=saves%2FPSX%2FCrash.sav")" = 401 ] || fail "save without PIN"
for bad in "games%2FNES%2FMega%20Man%202%20(USA).nes" "saves%2F..%2Fspark%2Fweb.ini" "spark%2Fweb.ini"; do
  [ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/file?pin=4321&path=$bad")" = 404 ] || fail "served $bad"
done
curl -s -o "$T/all.zip" "$U/api/saves.zip?pin=4321&kind=saves" || fail "zip"
python3 - "$T/all.zip" <<'P' || fail "saves zip"
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None
assert sorted(z.namelist()) == ["saves/PSX/Crash.sav", "saves/SNES/EarthBound (USA).sav"], z.namelist()
assert z.read("saves/SNES/EarthBound (USA).sav") == b"save-one"
P
curl -s -o "$T/snes.zip" "$U/api/saves.zip?pin=4321&kind=savestates&folder=SNES"
python3 -c 'import sys,zipfile;assert zipfile.ZipFile(sys.argv[1]).namelist()==["savestates/SNES/EarthBound (USA)_1.ss"]' "$T/snes.zip" || fail "states zip"
# Game details: a Skraper gamelist.xml for a system.
cat > "$T/gamelist.xml" <<'X'
<?xml version="1.0"?>
<gameList>
  <game><path>./EarthBound (USA).sfc</path><name>EarthBound</name><desc>A boy &amp; his friends.</desc><players>1</players></game>
  <game><path>./Not Here (USA).sfc</path><name>Not Here</name><genre>Puzzle</genre></game>
</gameList>
X
api --data-binary "@$T/gamelist.xml" "$U/api/details/upload?system=SNES" | grep -q '"games":2' || fail "gamelist upload"
test -s "$T/sd/spark/meta/SNES.xml" || fail "gamelist not saved"
api "$U/api/details" | grep -q '"id":"SNES","name":"Super Nintendo","games":2,"matched":1' || fail "details list: $(api "$U/api/details")"
api --data-binary "@$T/gamelist.xml" "$U/api/details/upload?system=Nope" | grep -q '"ok":false' || fail "unknown system accepted"
echo '<gameList></gameList>' > "$T/empty.xml"
api --data-binary "@$T/empty.xml" "$U/api/details/upload?system=NES" | grep -q 'No games with details' || fail "empty list accepted"
for _ in $(seq 20); do grep -q "SNES: 2 games from gamelist.xml" "$T/spark.log" && break; sleep 0.3; done
grep -q "SNES: 2 games from gamelist.xml" "$T/spark.log" || fail "Spark didn't read the new gamelist.xml"
# The count of games with details (from any source) reaches the page.
for _ in $(seq 20); do api "$U/api/details" | grep -q '{"id":"SNES","name":"Super Nintendo","have":1,"games":12}' && break; sleep 0.3; done
api "$U/api/details" | grep -q '{"id":"SNES","name":"Super Nintendo","have":1,"games":12}' || fail "details count: $(api "$U/api/details")"
api --data '{"system":"SNES"}' "$U/api/details/remove" | grep -q '"ok":true' || fail "remove gamelist"
test ! -e "$T/sd/spark/meta/SNES.xml" || fail "gamelist not removed"

# Sources and Hide systems, as on the TV's Settings.
for _ in $(seq 20); do api "$U/api/prefs" | grep -q '"sources"' && break; sleep 0.3; done
api "$U/api/prefs" | grep -q '"key":"art_libretro","label":"Box art from libretro","about":"[^"]*","on":true' || fail "prefs: $(api "$U/api/prefs")"
api --data '{"source":"art_libretro","on":false}' "$U/api/prefs" | grep -q '"ok":true' || fail "source switch"
for _ in $(seq 20); do grep -q "^art_libretro=off" "$T/sd/spark/settings.ini" 2>/dev/null && break; sleep 0.3; done
grep -q "^art_libretro=off" "$T/sd/spark/settings.ini" || fail "libretro not switched off"
api --data '{"system":"NES","hidden":true}' "$U/api/prefs" | grep -q '"ok":true' || fail "hide switch"
for _ in $(seq 20); do api "$U/api/prefs" | grep -q '"id":"NES","name":"[^"]*","games":[0-9]*,"hidden":true' && break; sleep 0.3; done
api "$U/api/prefs" | grep -q '"id":"NES","name":"[^"]*","games":[0-9]*,"hidden":true' || fail "NES not hidden: $(api "$U/api/prefs")"
grep -q "^hidden_systems=NES" "$T/sd/spark/settings.ini" || fail "hidden not saved"
api --data '{"nothing":1}' "$U/api/prefs" | grep -q '"ok":false' || fail "bad prefs accepted"

# Settings backup: download, change things, put the backup back.
printf 'https://example.com/a.mp3\n' > "$T/sd/spark/radio-favorites.txt"
curl -s -o "$T/backup.json" "$U/api/backup?pin=4321"
python3 -c '
import json,sys
j=json.load(open(sys.argv[1]))
f=j["files"]
assert j["spark_backup"]==1, j
assert "settings.ini" in f and "hidden_systems=NES" in f["settings.ini"], f.keys()
assert f["radio-favorites.txt"]=="https://example.com/a.mp3\n"
assert not any(k in f for k in ("web.ini","screenscraper.ini","thegamesdb.ini")), f.keys()' "$T/backup.json" || fail "backup contents"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/backup")" = 401 ] || fail "backup without PIN"
api --data '{"system":"NES","hidden":false}' "$U/api/prefs" >/dev/null
for _ in $(seq 20); do grep -q "^hidden_systems=$" "$T/sd/spark/settings.ini" && break; sleep 0.3; done
printf 'x\n' > "$T/sd/spark/radio-favorites.txt"
api --data '{"files":{}}' "$U/api/restore" | grep -q "a Spark backup" || fail "bad backup accepted"
api --data '{"spark_backup":1,"files":{"web.ini":"pin=0000"}}' "$U/api/restore" | grep -q "empty" || fail "backup of other files accepted"
grep -q "^pin=4321" "$T/sd/spark/web.ini" || fail "restore wrote web.ini"
api --data-binary "@$T/backup.json" "$U/api/restore" | grep -q '"ok":true' || fail "restore"
grep -q "^hidden_systems=NES" "$T/sd/spark/settings.ini" || fail "settings not restored"
grep -q "example.com" "$T/sd/spark/radio-favorites.txt" || fail "radio favorites not restored"
for _ in $(seq 20); do grep -q "settings restored from a backup" "$T/spark.log" && break; sleep 0.3; done
for _ in $(seq 20); do api "$U/api/prefs" | grep -q '"id":"NES","name":"[^"]*","games":[0-9]*,"hidden":true' && break; sleep 0.3; done
api "$U/api/prefs" | grep -q '"id":"NES","name":"[^"]*","games":[0-9]*,"hidden":true' || fail "Spark didn't reload after the restore"

# Theme maker.
api "$U/api/theme" | grep -q '"bases":\[{"id":"midnight"' || fail "theme bases: $(api "$U/api/theme")"
api --data '{"name":"Mine","bg":"#12zz34","panel":"#222233","accent":"#33AA77","text":"#EEEEEE"}' "$U/api/theme" | grep -q '"ok":false' || fail "bad color accepted"
api --data '{"name":"Mine","bg":"#101820","panel":"#1C2A36","accent":"#33AA77","text":"#EEEEEE","use":true}' "$U/api/theme" | grep -q '"ok":true' || fail "theme save"
grep -q "^accent=#33AA77" "$T/sd/spark/theme.ini" || fail "theme.ini not written"
for _ in $(seq 20); do grep -q "^theme=custom" "$T/sd/spark/settings.ini" && break; sleep 0.3; done
grep -q "^theme=custom" "$T/sd/spark/settings.ini" || fail "custom theme not in use"
api "$U/api/theme" | grep -q '"custom":{"name":"Mine"' || fail "custom theme not listed"
api --data '{"remove":true}' "$U/api/theme" | grep -q '"ok":true' || fail "theme remove"
[ -e "$T/sd/spark/theme.ini" ] && fail "theme.ini still there"
for _ in $(seq 20); do grep -q "^theme=midnight" "$T/sd/spark/settings.ini" && break; sleep 0.3; done
grep -q "^theme=midnight" "$T/sd/spark/settings.ini" || fail "theme didn't go back to midnight"

# Wallpapers.
python3 -c "
import zlib, struct, sys
def png(w, h, path):
    raw = b''.join(b'\\x00' + bytes([40, 90, 160]) * w for _ in range(h))
    def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\\x89PNG\\r\\n\\x1a\\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
png(640, 480, sys.argv[1]); png(320, 240, sys.argv[2])" "$T/wall.png" "$T/small.png"
api -H "X-Spark-Wall: home" -H "X-Spark-Show: 30" --data-binary "@$T/small.png" "$U/api/wallpaper-image" | grep -q "640" || fail "wrong-size wallpaper accepted"
api -H "X-Spark-Wall: ../x" --data-binary "@$T/wall.png" "$U/api/wallpaper-image" | grep -q '"ok":false' || fail "bad wallpaper id accepted"
api -H "X-Spark-Wall: home" -H "X-Spark-Show: 30" --data-binary "@$T/wall.png" "$U/api/wallpaper-image" | grep -q '"ok":true' || fail "wallpaper upload"
cmp -s "$T/wall.png" "$T/sd/spark/wallpapers/home.png" || fail "wallpaper not saved"
grep -qx "home=30" "$T/sd/spark/wallpapers.ini" || fail "wallpapers.ini: $(cat "$T/sd/spark/wallpapers.ini")"
api "$U/api/wallpapers" | grep -q '"home":30' || fail "wallpaper list"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/wallpaper?pin=4321&id=home")" = 200 ] || fail "wallpaper download"
api --data '{"id":"home","show":75}' "$U/api/wallpaper" | grep -q '"ok":true' || fail "wallpaper fade"
grep -qx "home=75" "$T/sd/spark/wallpapers.ini" || fail "fade not saved"
for _ in $(seq 20); do grep -q "wallpapers: 1 set" "$T/spark.log" && break; sleep 0.3; done
grep -q "wallpapers: 1 set" "$T/spark.log" || fail "Spark didn't load the wallpaper"
api --data '{"id":"home","remove":true}' "$U/api/wallpaper" | grep -q '"ok":true' || fail "wallpaper remove"
[ -e "$T/sd/spark/wallpapers/home.png" ] && fail "wallpaper still there"

echo "web: passed ($before -> $after games)"
