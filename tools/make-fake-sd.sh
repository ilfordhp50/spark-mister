#!/bin/sh
# Builds a pretend MiSTer SD card for trying Spark on a PC:
#   tools/make-fake-sd.sh /tmp/fakesd && build/desktop/spark --root /tmp/fakesd
set -e
SD=${1:?usage: make-fake-sd.sh DIR}
mkdir -p "$SD/_Console" "$SD/_Arcade" "$SD/games" "$SD/spark"
for c in NES_20250101 SNES_20250105 MegaDrive_20250101 SMS_20250101 Gameboy_20250101 GBA_20250101 \
         TurboGrafx16_20250101 PSX_20250301 NeoGeo_20250101 Atari7800_20250101; do
  : > "$SD/_Console/$c.rbf"
done
# Older and other cores, for Settings > Library > Cores and Apps > Cores.
mkdir -p "$SD/_Computer" "$SD/_Unstable" "$SD/_Other"
for c in SNES_20241020 GBA2P_20250101 Saturn_20250101 Vectrex_20250101 WonderSwan_20250101; do : > "$SD/_Console/$c.rbf"; done
for c in C64_20250101 Minimig_20250101 ao486_20250101 AtariST_20250101 ZX-Spectrum_20250101 MSX_20250101 \
         Apple-II_20250101 BBCMicro_20250101 X68000_20250101; do : > "$SD/_Computer/$c.rbf"; done
: > "$SD/_Unstable/SNES_unstable_20250210_a1b2.rbf"
: > "$SD/_Other/Chess_20250101.rbf"
mk() { mkdir -p "$SD/games/$1"; shift_dir=$1; shift; for f in "$@"; do : > "$SD/games/$shift_dir/$f"; done; }
mk NES "Super Mario Bros. 3 (USA) (Rev 1).nes" "The Legend of Zelda (USA).nes" "Mega Man 2 (USA).nes" \
       "Castlevania (USA).nes" "Metroid (USA).nes" "Kirby's Adventure (USA).nes" "Contra (USA).nes" \
       "Duck Tales (USA).nes" "Punch-Out!! (USA).nes" "Tetris (USA).nes"
mk SNES "Super Metroid (Japan, USA) (En,Ja).sfc" "Chrono Trigger (USA).sfc" "Super Mario World (USA).sfc" \
        "The Legend of Zelda - A Link to the Past (USA).sfc" "Donkey Kong Country (USA) (Rev 2).sfc" \
        "EarthBound (USA).sfc" "F-Zero (USA).sfc" "Secret of Mana (USA).sfc" "Super Mario Kart (USA).sfc" \
        "Final Fantasy III (USA) (Rev 1).sfc" "Mega Man X (USA).sfc" "Street Fighter II Turbo (USA).sfc"
mk Genesis "Sonic The Hedgehog 2 (World).md" "Streets of Rage 2 (USA).md" "Gunstar Heroes (USA).md"
mk SMS "Alex Kidd in Miracle World (USA, Europe).sms" "Phantasy Star (USA, Europe).sms"
mk GAMEBOY "Tetris (World) (Rev 1).gb" "Pokemon - Red Version (USA, Europe).gb" "Link's Awakening DX (USA).gbc" boot.rom
mk GBA "Metroid Fusion (USA).gba" "Advance Wars (USA).gba" boot.rom
mk TGFX16 "Bonk's Adventure (USA).pce"
mk PSX/"Castlevania - Symphony of the Night (USA)" "Castlevania - Symphony of the Night (USA).cue" "Castlevania - Symphony of the Night (USA).bin"
mk PSX "Final Fantasy VII (USA) (Disc 1).chd" "Final Fantasy VII (USA) (Disc 2).chd" "Final Fantasy VII (USA) (Disc 3).chd" "Crash Bandicoot (USA).chd" boot.rom
mk NEOGEO "mslug.neo"
mk ATARI2600 "Pitfall! (USA).a26" "Adventure (USA).a26"
: > "$SD/_Arcade/Pac-Man (Midway).mra"
: > "$SD/_Arcade/Galaga (Namco rev. B).mra"
# A zip of NES games, to check Spark looks inside zips.
if command -v python3 >/dev/null; then
python3 - "$SD/games/NES/Homebrew.zip" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "w") as z:
    for n in ["Micro Mages (World).nes", "Lizard (World).nes", "readme.txt"]:
        z.writestr(n, b"")
PY
fi
echo "Fake SD card ready in $SD"
