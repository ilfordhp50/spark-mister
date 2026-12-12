#!/usr/bin/env bash
# In-game hotkeys in Main's advanced button maps: Spark writes its combos,
# keeps an entry the player made in Main's own Advanced menu, follows a
# changed combo, and takes only its own entries out when turned off.
#   tools/test-hotkeys.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
mkdir -p "$T/sd/spark" "$T/sd/config/inputs"
IN="$T/sd/config/inputs"
run() { SPARK_ART_BASE=http://127.0.0.1:1 "$SPARK" --headless --root "$T/sd" --fast --keys "${1:-wait}" > "$T/run.log" 2>&1 || true; }
# entries FILE: one line per entry, "out=a,b,c,d in=a,b,c,d"
entries() {
  python3 -I - "$1" <<'P'
import struct, sys
d = open(sys.argv[1], 'rb').read()
for i in range(len(d) // 24):
    m = struct.unpack_from('<I4H4Hi', d, i * 24)
    if m[5] == 0: break
    print('out=%s in=%s' % (','.join(map(str, m[1:5])), ','.join(map(str, m[5:9]))))
P
}
# The player's own entry for the Sim pad in SNES: Y + B -> keyboard A (30).
python3 -I - "$IN/SNES_advanced_input_1234_0002_v1.map" <<'P'
import struct, sys
b = bytearray(768)
struct.pack_into('<I4H4Hi', b, 0, 0, 30, 0, 0, 0, 0x134, 0x131, 0, 0, 0)
open(sys.argv[1], 'wb').write(b)
P

# 1. Written at start, for every core, the player's entry kept.
run
grep -q "hotkeys written" "$T/run.log" || fail "nothing written"
G="$IN/GBA_advanced_input_1234_0002_v1.map"
[ -f "$G" ] || fail "no GBA map"
entries "$G" | grep -qx "out=56,59,0,0 in=314,311,0,0" || fail "GBA: Select + R1 -> Alt+F1 missing"
entries "$G" | grep -qx "out=59,0,0,0 in=314,310,0,0" || fail "GBA: Select + L1 -> F1 missing"
entries "$G" | grep -qx "out=88,0,0,0 in=314,315,0,0" || fail "GBA: Select + Start -> F12 missing"
S="$IN/SNES_advanced_input_1234_0002_v1.map"
[ "$(entries "$S" | head -1)" = "out=30,0,0,0 in=308,305,0,0" ] || fail "the player's SNES entry was lost"
[ "$(entries "$S" | wc -l)" = 6 ] || fail "SNES should have the player's entry + 5"
M="$IN/Genesis_advanced_input_1234_0002_v1.map"
[ "$(entries "$M")" = "out=88,0,0,0 in=314,315,0,0" ] || fail "Genesis should only get the menu hotkey"

# 2. Nothing changes on a second start: no writes.
run
grep -q "hotkeys written" "$T/run.log" && fail "rewrote unchanged files"

# 3. A changed combo (Save 2 = Select + X), recorded on the Hotkeys page.
run "wait,down,right,a,down,down,down,down,down,down,down,down,a,down,down,a,paddown314,paddown307,padup307,padup314,wait"
grep -q "^save2=Select+X$" "$T/sd/spark/hotkeys.ini" || fail "hotkeys.ini not updated"
entries "$G" | grep -qx "out=56,60,0,0 in=314,307,0,0" || fail "Save 2 not moved to Select + X"
entries "$G" | grep -q "out=56,60,0,0 in=314,313" && fail "old Save 2 combo left behind"

# 4. Turned off: Spark's entries go, the player's stays, empty files go.
echo "hotkeys=0" >> "$T/sd/spark/settings.ini"
run
[ -f "$G" ] && fail "GBA map should be gone"
[ "$(entries "$S")" = "out=30,0,0,0 in=308,305,0,0" ] || fail "SNES should keep only the player's entry"
echo "hotkeys: passed"
