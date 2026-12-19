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
for name, files in [("samsho2", ["063-p1.p1", "063-c1.c1"]), ("neogeo", ["sp-s2.sp1"]),
                    ("fatfury1", ["033-p1.p1"]), ("aof", ["044-p1.p1"])]:
    with zipfile.ZipFile(d + "/" + name + ".zip", "w") as z:
        for n in files: z.writestr(n, b"")
PY
cat > "$N/romsets.xml" <<'X'
<romsets>
	<!-- <romset name="samsho2"/> a sample in a comment is ignored -->
	<romset name="kof98" altname="The King of Fighters &apos;98 (NGM-2420)" publisher="SNK" year="1998">
		<file name="242-p1.p1" index="4"/>
		<file name="242-c1.c1" index="64"/>
		<file name="../000-lo.lo" index="1"/>
	</romset>
	<romset name="samsho2,samsh2a" altname="Samurai Shodown II" publisher="SNK" year="1994">
		<file name="063-p1.p1" index="4"/>
		<file name="063-c1.c1" index="64"/>
	</romset>
	<romset name="fatfury1" altname="Fatal Fury - King of Fighters" publisher="SNK" year="1991"/>
	<romset name="aof" altname="Art of Fighting" publisher="SNK" year="1992">
		<file name="044-p1.p1" index="4"/>
		<file name="044-c1.c1" index="64"/>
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
[ "$(echo "$neo" | wc -l)" = 6 ] || fail "expected 6 Neo Geo games: $neo"

# Starting each romset: the folder or zip path, type f, index 1 (like .neo).
for p in "$N/kof98" "$N/samsho2.zip"; do
    printf 'NeoGeo\t%s\n' "$p" > "$T/sd/spark/recent.txt"
    run "wait,wait,a,wait,wait,wait"
    f=$(mgl)
    [ -n "$f" ] || fail "no launch for $p"
    grep -q '<rbf>_Console/NeoGeo_20250101</rbf>' "$f" || fail "core: $(cat "$f")"
    grep -qF "type=\"f\" index=\"1\" path=\"../../../../..$p\"" "$f" || fail "file entry: $(cat "$f")"
done
L="$T/sd/spark/launch.log"
grep -q 'neo geo set "samsho2".*2 file(s) listed, 0 missing' "$L" || fail "launch.log: $(cat "$L")"
grep -q '^\[.*\] mgl: *<rbf>' "$L" || fail "launch.log has no MGL: $(cat "$L")"

# A set listed without files (a Darksoft romsets.xml) or missing a file is
# not started: Spark says why and logs it.
for c in "fatfury1|without its files" "aof|missing: 044-c1.c1"; do
    set_=${c%%|*}; want=${c#*|}
    rm -f "$L"
    printf 'NeoGeo\t%s\n' "$N/$set_.zip" > "$T/sd/spark/recent.txt"
    run "wait,wait,a,wait,wait,wait"
    [ -z "$(mgl)" ] || fail "$set_ was started"
    grep -q "$want" "$L" || fail "$set_: launch.log: $(cat "$L")"
    grep -q "not started" "$L" || fail "$set_: no reason logged"
done
echo "neogeo: ok"
