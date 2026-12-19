#!/usr/bin/env bash
# Cores: a system's games use the core picked in Settings > Library > Cores
# (or the newest one), and Apps > Cores starts a core with nothing loaded.
#   tools/test-cores.sh build/desktop/spark
set -euo pipefail
SPARK=$(realpath "$1")
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -20 "$T/run.log" 2>/dev/null; exit 1; }
tools/make-fake-sd.sh "$T/sd" >/dev/null
export SPARK_ART_BASE=http://127.0.0.1:1 SPARK_META_BASE=http://127.0.0.1:1 SPARK_WEB_PORT=0
run() { "$SPARK" --headless --root "$T/sd" --fast --keys "$1" > "$T/run.log" 2>&1 || true; }
mgl() { grep -o 'load_core .*' "$T/run.log" | head -1 | cut -d' ' -f2-; }
printf 'start_with=home\n' > "$T/sd/spark/settings.ini"
printf 'SNES\t%s\n' "$T/sd/games/SNES/Chrono Trigger (USA).sfc" > "$T/sd/spark/recent.txt"

# Automatic: the newest core in _Console (not the _Unstable one).
run "wait,wait,a,wait,wait,wait"
grep -q "<rbf>_Console/SNES_20250105</rbf>" "$(mgl)" || fail "automatic core: $(cat "$(mgl)")"

# Picked in Settings > Library > Cores: Super Nintendo, the oldest core (last in the list).
keys="wait,wait,down,down,right,a,wait,down,down,down,down,a,wait,down,down,a,wait,down,a,wait,down,down,down,a,wait"
run "$keys"
grep -q "^core_SNES=_Console/SNES_20241020$" "$T/sd/spark/settings.ini" || fail "choice not saved: $(grep core_ "$T/sd/spark/settings.ini")"
run "wait,wait,a,wait,wait,wait"
grep -q "<rbf>_Console/SNES_20241020</rbf>" "$(mgl)" || fail "picked core not used: $(cat "$(mgl)")"

# A picked core that's gone: back to the newest.
sed -i 's#^core_SNES=.*#core_SNES=_Console/SNES_19990101#' "$T/sd/spark/settings.ini"
run "wait,wait,a,wait,wait,wait"
grep -q "<rbf>_Console/SNES_20250105</rbf>" "$(mgl)" || fail "missing core not replaced: $(cat "$(mgl)")"

# Apps > Cores > the first computer (Amiga): just the core, no game.
run "wait,wait,down,down,right,right,a,wait,a,wait,a,wait,wait,wait"
grep -q "starting the Amiga core with nothing loaded" "$T/run.log" || fail "core not started"
grep -q "<rbf>_Computer/Minimig_20250101</rbf>" "$(mgl)" || fail "core launch file: $(cat "$(mgl)")"
grep -q "<file" "$(mgl)" && fail "core launch file has a game in it"
echo "cores: passed"
