#!/usr/bin/env bash
# The box art finder: best guesses, and the upload page's suggestions, picks,
# own pictures and "no box art", against a local copy of the collection.
#   tools/test-artfinder.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
ART=$((PORT + 1))
PID=""; SRV=""
trap 'kill $PID $SRV 2>/dev/null || true; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/spark.log" 2>/dev/null; exit 1; }

# The collection: a few SNES names, some only close to the games on the card.
D="$T/srv/Nintendo - Super Nintendo Entertainment System/Named_Boxarts"
mkdir -p "$D"
python3 - "$D" <<'P'
import sys, zlib, struct
def png(path, rgb):
    raw = b"".join(b"\0" + bytes(rgb) * 32 for _ in range(40))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 32, 40, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
for i, n in enumerate(["Chrono Trigger (USA)", "Mega Man X (USA) (Rev 1)", "Mega Man X2 (USA)",
                       "Super Mario World (Europe) (Rev 1)", "Super Mario World 2 - Yoshi's Island (USA)",
                       "EarthBound (USA) (Beta)", "Secret of Mana 2 (Japan)", "Super Mario All-Stars (USA)"]):
    png(sys.argv[1] + "/" + n + ".png", (40 * i % 255, 120, 200))
P
(cd "$T/srv" && exec python3 -m http.server "$ART" --bind 127.0.0.1 >/dev/null 2>&1) &
SRV=$!

tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark"
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
printf 'art_guess=1\n' > "$T/sd/spark/settings.ini"
export SPARK_ART_BASE="http://127.0.0.1:$ART" SPARK_WEB_PORT=$PORT
keys=$(printf 'wait,%.0s' $(seq 60))wait
"$SPARK" --headless --root "$T/sd" --keys "$keys" > "$T/spark.log" 2>&1 &
PID=$!
U="http://127.0.0.1:$PORT"
for _ in $(seq 50); do curl -s -o /dev/null "$U/" && break; sleep 0.2; done
api() { curl -s -H "X-Spark-Pin: 4321" "$@"; }
B="$T/sd/spark/boxart/SNES"

# 1. Best guesses: same title, other region or revision; not betas, not unsure ones.
for _ in $(seq 60); do grep -q "best guesses" "$T/spark.log" && break; sleep 0.3; done
grep -q "^SNES/Mega Man X (USA)	Mega Man X (USA) (Rev 1)$" "$T/sd/spark/boxart/guessed.txt" || fail "Mega Man X not guessed"
grep -q "^SNES/Super Mario World (USA)	Super Mario World (Europe) (Rev 1)$" "$T/sd/spark/boxart/guessed.txt" || fail "SMW not guessed"
test -s "$B/Mega Man X (USA).png" || fail "guessed picture not saved"
grep -q "EarthBound" "$T/sd/spark/boxart/guessed.txt" && fail "a beta was guessed"
grep -q "Secret of Mana" "$T/sd/spark/boxart/guessed.txt" && fail "an unsure match was guessed"

# 2. Games without box art.
for _ in $(seq 40); do api "$U/api/games" | grep -q EarthBound && break; sleep 0.3; done
api "$U/api/art/missing" | grep -q 'games/SNES/EarthBound (USA).sfc' || fail "EarthBound not listed as missing"
api "$U/api/art/missing" | grep -q 'Mega Man X (USA)' && fail "Mega Man X listed as missing"

# 3. Suggestions for a game, and for typed words.
eb=$(python3 -c 'import urllib.parse;print(urllib.parse.quote("games/SNES/EarthBound (USA).sfc"))')
r=$(api "$U/api/art/suggest?path=$eb")
echo "$r" | grep -q '"name":"EarthBound (USA) (Beta)"' || fail "no suggestion for EarthBound: $r"
echo "$r" | grep -q "127.0.0.1:$ART" || fail "no preview address"
r=$(api "$U/api/art/suggest?path=$eb&q=mario")
python3 -c 'import json,sys; r=json.loads(sys.argv[1])["results"]; assert r and all("Mario" in x["name"] for x in r[:3]), r' "$r" || fail "search mario: $r"

# 4. Picking one.
api --data '{"path":"games/SNES/EarthBound (USA).sfc","name":"EarthBound (USA) (Beta)"}' "$U/api/art/pick" | grep -q '"ok":true' || fail "pick"
test -s "$B/EarthBound (USA).png" || fail "picked picture not saved"
api "$U/api/art/missing" | grep -q EarthBound && fail "EarthBound still missing"
api --data '{"path":"games/SNES/EarthBound (USA).sfc","name":"Not There (USA)"}' "$U/api/art/pick" | grep -q '"ok":false' || fail "a missing name was accepted"
api --data '{"path":"games/../../etc/passwd","name":"x"}' "$U/api/art/pick" | grep -q '"ok":false' || fail "unknown game accepted"

# 5. Your own picture, and something that isn't one.
som=$(python3 -c 'import urllib.parse;print(urllib.parse.quote("games/SNES/Secret of Mana (USA).sfc"))')
cp "$D/Chrono Trigger (USA).png" "$T/own.png"
api -H "Content-Type: image/png" --data-binary "@$T/own.png" "$U/api/art/upload?path=$som" | grep -q '"ok":true' || fail "own picture"
cmp -s "$T/own.png" "$B/Secret of Mana (USA).png" || fail "own picture not saved"
head -c 2000 /dev/urandom > "$T/junk"
api --data-binary "@$T/junk" "$U/api/art/upload?path=$som" | grep -q '"ok":false' || fail "junk accepted as a picture"

# 6. No box art: gone, and not fetched or guessed again.
api --data '{"path":"games/SNES/Mega Man X (USA).sfc"}' "$U/api/art/clear" | grep -q '"ok":true' || fail "clear"
test -e "$B/Mega Man X (USA).png" && fail "cleared picture still there"
grep -q "^SNES/Mega Man X (USA)$" "$T/sd/spark/boxart/cleared.txt" || fail "not remembered as cleared"
kill $PID; wait $PID 2>/dev/null || true
"$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/spark.log" 2>&1 || true
test -e "$B/Mega Man X (USA).png" && fail "cleared picture came back"
test -s "$B/EarthBound (USA).png" || fail "picked picture lost"
echo "artfinder: passed"
