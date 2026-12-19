#!/bin/sh
# TheGamesDB: which game is picked, built on its own; and with a Spark
# binary, a lookup against a pretend server.
#   tools/test-tgdb.sh [build/desktop/spark]
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
srv=
trap '[ -n "$srv" ] && kill "$srv" 2>/dev/null; rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -pthread -o "$out/t" tests/tgdb_test.cpp src/tgdb.cpp src/wiki.cpp src/screenscraper.cpp src/net.cpp \
    $(sdl2-config --cflags 2>/dev/null)
"$out/t"
[ -n "$1" ] || exit 0
spark=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")

# The pretend server: answers by path, and logs what it was asked.
cat > "$out/srv.py" <<'P'
import http.server, json, sys, urllib.parse
log = open(sys.argv[2], "a")
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query)
        log.write(u.path + " " + q.get("name", [""])[0] + " " + q.get("filter[platform]", [""])[0] + "\n"); log.flush()
        if q.get("apikey", [""])[0] != "testkey":
            self.send_response(403); self.end_headers(); return
        base = {"code": 200, "status": "Success", "remaining_monthly_allowance": 900, "extra_allowance": 0}
        if u.path == "/v1/API/Limit": body = {"remaining_monthly_allowance": 950, "extra_allowance": 0}
        elif u.path == "/v1/Genres": body = dict(base, data={"genres": {"5": {"id": 5, "name": "Puzzle"}}})
        elif u.path == "/v1/Developers": body = dict(base, data={"developers": {"7": {"id": 7, "name": "HAL Laboratory"}}})
        elif u.path == "/v1/Publishers": body = dict(base, data={"publishers": {"9": {"id": 9, "name": "Nintendo"}}})
        elif u.path == "/v1.1/Games/ByGameName":
            games = []
            if q["name"][0] == "Tetris":
                games = [{"id": 1, "game_title": "Tetris", "release_date": "1989-06-14", "platform": 4, "players": 2,
                          "overview": "Falling blocks from TheGamesDB.", "genres": [5], "developers": [7], "publishers": [9]}]
            body = dict(base, data={"count": len(games), "games": games})
        else:
            self.send_response(404); self.end_headers(); return
        b = json.dumps(body).encode(); self.send_response(200)
        self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b)))
        self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass
http.server.HTTPServer(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
P
port=28977
python3 "$out/srv.py" $port "$out/asked.log" & srv=$!
sleep 1
sd="$out/sd"
mkdir -p "$sd/games/GAMEBOY" "$sd/spark"
printf 'x' > "$sd/games/GAMEBOY/Tetris (World).gb"
printf 'x' > "$sd/games/GAMEBOY/Zzz Unknown Game (USA).gb"
printf 'apikey=testkey\n' > "$sd/spark/thegamesdb.ini"
printf 'wiki=off\n' > "$sd/spark/settings.ini"
run() {
    SPARK_TGDB_BASE=http://127.0.0.1:$port SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
        "$spark" --headless --root "$sd" --fast --keys "$1" > "$out/run.log" 2>&1
}
# All games: Tetris first; Y opens its details (looked up), then the other game's.
run "wait,a,wait,y,wait,wait,shot:$out/tetris.bmp,b,down,y,wait,wait,b"
grep -q "thegamesdb: Tetris: found" "$out/run.log" || { cat "$out/run.log"; echo "tgdb: Tetris not found"; exit 1; }
grep -q "thegamesdb: Zzz Unknown Game: not found" "$out/run.log" || { echo "tgdb: no answer for the unknown game"; exit 1; }
grep -q "Falling blocks from TheGamesDB" "$sd/spark/meta/tgdb-Gameboy.tsv" || { echo "tgdb: not kept on the card"; exit 1; }
grep -q "HAL Laboratory" "$sd/spark/meta/tgdb-Gameboy.tsv" || { echo "tgdb: developer name missing"; exit 1; }
grep -q "/v1.1/Games/ByGameName Tetris 4" "$out/asked.log" || { echo "tgdb: wrong search"; cat "$out/asked.log"; exit 1; }
n=$(grep -c ByGameName "$out/asked.log")
# Again: answers come from the card, nothing more is asked.
run "wait,a,wait,y,wait,b,down,y,wait,b"
[ "$(grep -c ByGameName "$out/asked.log")" = "$n" ] || { echo "tgdb: asked again"; exit 1; }
# Switched off: not asked, and not shown.
printf 'wiki=off\ntgdb=off\n' > "$sd/spark/settings.ini"
rm -f "$sd/spark/meta/tgdb-Gameboy.tsv"
run "wait,a,wait,y,wait,b"
[ "$(grep -c ByGameName "$out/asked.log")" = "$n" ] || { echo "tgdb: asked while off"; exit 1; }
# A wrong key: refused, and Spark stops asking.
printf 'apikey=wrong\n' > "$sd/spark/thegamesdb.ini"
printf 'wiki=off\n' > "$sd/spark/settings.ini"
run "wait,a,wait,y,wait,b,down,y,wait,b"
grep -q "thegamesdb: refused" "$out/run.log" || { echo "tgdb: wrong key not noticed"; exit 1; }
[ -n "$TGDB_SHOT" ] && cp "$out/tetris.bmp" "$TGDB_SHOT"
echo "tgdb: lookups against the pretend server passed"
