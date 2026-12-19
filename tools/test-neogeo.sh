#!/usr/bin/env bash
# Neo Geo romsets: a folder or a zip of MAME-style files is one game, named by
# romsets.xml, and starts through the same slot as a .neo file.
#   tools/test-neogeo.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap '[ -n "${KEEP:-}" ] || rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
N="$T/sd/games/NEOGEO"
mkdir -p "$N/kof98" "$N/Hacks" "$N/BIOS"
for f in 242-p1.p1 242-s1.s1 242-c1.c1; do : > "$N/kof98/$f"; done
: > "$N/BIOS/sp-s2.sp1"
: > "$N/Hacks/garou hack.neo"
for f in 000-lo.lo sfix.sfix sm1.sm1 sp-s2.sp1; do : > "$N/$f"; done  # the BIOS
python3 - "$N" <<'PY'
import sys, zipfile
d = sys.argv[1]
for name, files in [("samsho2", ["063-p1.p1", "063-c1.c1"]), ("neogeo", ["sp-s2.sp1"])]:
    with zipfile.ZipFile(d + "/" + name + ".zip", "w") as z:
        for n in files: z.writestr(n, b"")
PY
cat > "$N/romsets.xml" <<'X'
<romsets>
	<romset name="kof98" altname="The King of Fighters &apos;98 (NGM-2420)" publisher="SNK" year="1998">
	</romset>
	<romset name="samsho2" altname="Samurai Shodown II" publisher="SNK" year="1994">
	</romset>
</romsets>
X
export SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=0
run() { "$SPARK" --headless --root "$T/sd" --fast --keys "$1" > "$T/run.log" 2>&1 || true; }
mgl() { grep -o 'load_core .*' "$T/run.log" | head -1 | cut -d' ' -f2-; }
printf 'start_with=home\n' > "$T/sd/spark/settings.ini"

run "wait,wait"
C="$T/sd/spark/games.cache"
neo=$(grep -P '^NeoGeo\t' "$C" || true)
echo "$neo" | grep -qP '\t/\t[^\t]*/kof98\tThe King of Fighters '"'"'98\t' || fail "folder romset not listed: $neo"
echo "$neo" | grep -qP '\t\.zip\t[^\t]*/samsho2\.zip\tSamurai Shodown II\t' || fail "zip romset not listed: $neo"
echo "$neo" | grep -q "garou hack.neo" || fail ".neo in a subfolder not listed"
echo "$neo" | grep -q "mslug.neo" || fail ".neo not listed"
echo "$neo" | grep -qi "neogeo.zip\|/BIOS" && fail "BIOS listed as a game: $neo"
[ "$(echo "$neo" | wc -l)" = 4 ] || fail "expected 4 Neo Geo games: $neo"

# Starting each romset: the folder or zip path, type f, index 1 (like .neo).
for p in "$N/kof98" "$N/samsho2.zip"; do
    printf 'NeoGeo\t%s\n' "$p" > "$T/sd/spark/recent.txt"
    run "wait,wait,a,wait,wait,wait"
    f=$(mgl)
    [ -n "$f" ] || fail "no launch for $p"
    grep -q '<rbf>_Console/NeoGeo_20250101</rbf>' "$f" || fail "core: $(cat "$f")"
    grep -qF "type=\"f\" index=\"1\" path=\"../../../../..$p\"" "$f" || fail "file entry: $(cat "$f")"
done
echo "neogeo: ok"
