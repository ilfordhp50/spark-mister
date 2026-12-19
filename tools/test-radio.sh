#!/bin/sh
# The radio: stream handling built on its own; and with a Spark binary,
# playing a pretend station (titles shown, metadata kept out of the audio,
# a non-MP3 station refused).
#   tools/test-radio.sh [build/desktop/spark]
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
srv=
trap '[ -n "$srv" ] && kill "$srv" 2>/dev/null; rm -rf "$out"' EXIT
${CXX:-c++} -std=c++17 -O1 -Wall -pthread -o "$out/t" tests/radio_test.cpp src/radio.cpp src/net.cpp
"$out/t"
[ -n "$1" ] || exit 0
spark=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")

cat > "$out/srv.py" <<'P'
import http.server, sys, time
META = 1000
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path == "/redirect":
            self.send_response(302); self.send_header("Location", "/stream"); self.end_headers(); return
        if self.path == "/aac":
            self.send_response(200); self.send_header("Content-Type", "audio/aacp"); self.end_headers()
            self.wfile.write(b"x" * 100); return
        icy = self.headers.get("Icy-MetaData") == "1"
        self.send_response(200); self.send_header("Content-Type", "audio/mpeg")
        if icy: self.send_header("icy-metaint", str(META))
        self.end_headers()
        try:
            for k in range(400):
                self.wfile.write(b"A" * META)
                if icy:
                    t = b"StreamTitle='Pretend Band - Test Song';" if k % 2 == 0 else b""
                    n = (len(t) + 15) // 16
                    self.wfile.write(bytes([n]) + t.ljust(n * 16, b"\0"))
                self.wfile.flush(); time.sleep(0.02)
        except Exception: pass
http.server.ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
P
port=28993
python3 -I "$out/srv.py" $port &
srv=$!
sleep 1

mkdir -p "$out/sd/games/SNES" "$out/sd/spark"
printf 'Pretend station\thttp://127.0.0.1:%s/redirect\tA test\nAAC station\thttp://127.0.0.1:%s/aac\t\n' $port $port \
    > "$out/sd/spark/radio.tsv"
# Home has no recent games, so it starts on the tiles: Radio is down, right, right.
# The 8 starter stations come first; ours are 9th and 10th.
SPARK_RADIO_PLAYER="cat > '$out/played.mp3'" SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
SPARK_WIKI_BASE=http://127.0.0.1:1 SPARK_TGDB_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=28994 \
    "$spark" --headless --root "$out/sd" \
    --keys "wait,down,right,right,a,down,a,down,down,down,down,down,down,down,down,a,wait,wait,wait,b,a,down,a,wait,wait,x" \
    > "$out/log" 2>&1 || true
grep -q "radio: playing Pretend station" "$out/log" || { echo "radio: the pretend station didn't start"; cat "$out/log"; exit 1; }
[ -s "$out/played.mp3" ] || { echo "radio: nothing reached the player"; exit 1; }
if grep -q StreamTitle "$out/played.mp3"; then echo "radio: metadata got into the audio"; exit 1; fi
[ -z "$(tr -d A < "$out/played.mp3")" ] || { echo "radio: the audio was changed"; exit 1; }
grep -q "an MP3 stream" "$out/log" || { echo "radio: the AAC station wasn't refused"; exit 1; }
echo "radio: playing a pretend station passed ($(wc -c < "$out/played.mp3") bytes played)"

# The upload page's buttons: Play a station, see it and its song, then Stop.
printf 'pin=4321\n' > "$out/sd/spark/web.ini"
SPARK_RADIO_PLAYER="cat > /dev/null" SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
SPARK_WIKI_BASE=http://127.0.0.1:1 SPARK_TGDB_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=28994 \
    "$spark" --headless --root "$out/sd" --keys "$(printf 'wait,%.0s' $(seq 14))wait" > "$out/log2" 2>&1 &
sp=$!
U=http://127.0.0.1:28994
api() { curl -s -H "X-Spark-Pin: 4321" "$@"; }
for _ in $(seq 50); do curl -s -o /dev/null "$U/" && break; sleep 0.2; done
api -X POST -d "{\"action\":\"play\",\"url\":\"http://127.0.0.1:$port/redirect\"}" "$U/api/radio" | grep -q '"ok":true' ||
    { kill $sp; echo "radio: the page's Play was refused"; exit 1; }
ok=
for _ in $(seq 30); do
    api "$U/api/live" | grep -q '"state":"playing","url":"http://127.0.0.1:'$port'/redirect","station":"Pretend station".*"song":"Pretend Band - Test Song"' && { ok=1; break; }
    sleep 0.3
done
[ -n "$ok" ] || { kill $sp; echo "radio: the page didn't see the station playing"; api "$U/api/live"; exit 1; }
api -X POST -d '{"action":"volume","value":40}' "$U/api/radio" > /dev/null
api -X POST -d '{"action":"stop"}' "$U/api/radio" > /dev/null
ok=
for _ in $(seq 20); do
    api "$U/api/live" | grep -q '"player":{"state":"off".*"volume":40' && { ok=1; break; }
    sleep 0.3
done
kill $sp 2>/dev/null || true
[ -n "$ok" ] || { echo "radio: the page's Stop or volume didn't work"; exit 1; }
grep -q "radio_volume=40" "$out/sd/spark/settings.ini" || { echo "radio: the page's volume wasn't saved"; exit 1; }
echo "radio: the upload page's play, volume and stop passed"
