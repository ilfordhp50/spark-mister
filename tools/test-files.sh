#!/usr/bin/env bash
# The upload page's file manager: lists, downloads, uploads, renames and
# deletes inside games/, saves/ and savestates/ only.
#   tools/test-files.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
PORT=$((20000 + RANDOM % 20000))
PID=
trap 'kill $PID 2>/dev/null || true; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
printf 'pin=4321\n' > "$T/sd/spark/web.ini"
mkdir -p "$T/sd/games/NEOGEO" "$T/sd/saves/SNES" "$T/sd/secret"
echo old > "$T/sd/games/NEOGEO/romsets.xml"
echo top-secret > "$T/sd/secret/key.txt"
ln -s "$T/sd/secret" "$T/sd/games/escape"
keys=$(printf 'wait,%.0s' $(seq 60))wait
SPARK_WEB_PORT=$PORT SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 \
    "$SPARK" --headless --root "$T/sd" --fast --keys "$keys" > "$T/run.log" 2>&1 &
PID=$!
for _ in $(seq 50); do curl -s -o /dev/null "http://127.0.0.1:$PORT/" && break; sleep 0.2; done
U="http://127.0.0.1:$PORT"
get() { curl -s -H "X-Spark-Pin: 4321" "$U$1"; }
code() { curl -s -o /dev/null -w '%{http_code}' -H "X-Spark-Pin: 4321" "$@"; }
post() { curl -s -o /dev/null -w '%{http_code}' -H "X-Spark-Pin: 4321" -X POST --data "$2" "$U$1"; }

top=$(get "/api/fm/list?path=")
echo "$top" | grep -q '"name":"games"' || fail "top: $top"
echo "$top" | grep -q '"name":"spark"' && fail "spark/ shown at the top: $top"
get "/api/fm/list?path=games/NEOGEO" | grep -q '"name":"romsets.xml","dir":false,"size":4' || fail "list NEOGEO"

# Only the three folders, no climbing out, no following a link out.
for p in spark linux "games/../spark" "games/escape" "games/escape/key.txt" "/etc"; do
    c=$(code "$U/api/fm/list?path=$(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$p")")
    [ "$c" = 400 ] || fail "$p listed ($c)"
done
[ "$(code "$U/api/fm/download?path=games/escape/key.txt")" = 404 ] || fail "downloaded through a link"
[ "$(code "$U/api/fm/download?path=spark/web.ini")" = 404 ] || fail "downloaded spark/web.ini"
[ "$(get "/api/fm/download?path=games/NEOGEO/romsets.xml")" = old ] || fail "download"
[ "$(code "$U/api/fm/list?path=games")" = 200 ] || fail "games not listable"
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/fm/list?path=games")" = 401 ] || fail "no PIN needed"

# Upload: new, then exists (409), then replace.
up() { curl -s -o /dev/null -w '%{http_code}' -H "X-Spark-Pin: 4321" -H "X-Spark-Path: $1" -H "X-Spark-Name: $2" $3 \
          --data-binary "$4" "$U/api/fm/upload"; }
[ "$(up games/NEOGEO new.zip "" zipdata)" = 200 ] || fail "upload"
[ "$(cat "$T/sd/games/NEOGEO/new.zip")" = zipdata ] || fail "upload content"
[ "$(up games/NEOGEO romsets.xml "" new)" = 409 ] || fail "overwrote without asking"
[ "$(up games/NEOGEO romsets.xml "-H X-Spark-Replace:1" new)" = 200 ] || fail "replace"
[ "$(cat "$T/sd/games/NEOGEO/romsets.xml")" = new ] || fail "replace content"
[ "$(up spark x.ini "" boom)" = 400 ] || fail "uploaded into spark/"
[ "$(up "games/escape" x.txt "" boom)" = 400 ] || fail "uploaded through a link"
[ "$(up games/NEOGEO "../../spark/web.ini" "" boom)" = 200 ] && [ -f "$T/sd/games/NEOGEO/web.ini" ] || fail "name with a path"
grep -q '^pin=4321$' "$T/sd/spark/web.ini" || fail "web.ini changed"

# Folders, rename, delete.
[ "$(post /api/fm/mkdir '{"path":"saves/SNES","name":"Backup"}')" = 200 ] && [ -d "$T/sd/saves/SNES/Backup" ] || fail mkdir
[ "$(post /api/fm/rename '{"path":"games/NEOGEO/new.zip","name":"mslug.zip"}')" = 200 ] && [ -f "$T/sd/games/NEOGEO/mslug.zip" ] || fail rename
[ "$(post /api/fm/rename '{"path":"games/NEOGEO/mslug.zip","name":"../../x.zip"}')" = 200 ] && [ -f "$T/sd/games/NEOGEO/x.zip" ] || fail "rename with a path"
[ "$(post /api/fm/delete '{"path":"games"}')" = 400 ] || fail "deleted games/"
[ "$(post /api/fm/delete '{"path":"games/escape/key.txt"}')" = 400 ] || fail "deleted through a link"
[ -f "$T/sd/secret/key.txt" ] || fail "secret gone"
[ "$(post /api/fm/delete '{"path":"saves/SNES"}')" = 200 ] && [ ! -e "$T/sd/saves/SNES" ] || fail "delete folder"
[ "$(post /api/fm/delete '{"path":"games/NEOGEO/x.zip"}')" = 200 ] && [ ! -e "$T/sd/games/NEOGEO/x.zip" ] || fail "delete file"
echo "files: ok"
