# Testing Stage 1 on the MiSTer

Small steps, each one on its own. If a step goes wrong, stop there and send
`spark/spark.log` from the SD card (`spark.log.old` is the run before).

## 0. Get the files on the card

1. Download `spark-X.Y.Z-mister.zip` from the latest run of the **Build**
   workflow (Actions tab → Build → *spark-mister* artifact), or from a release.
2. Unzip it at the root of the SD card, so you get `/media/fat/spark/` and two
   files in `/media/fat/Scripts/`. Over the network:
   `scp -r spark Scripts root@<mister-ip>:/media/fat/` (password `1`).
3. Check `MiSTer.ini` doesn't have `fb_terminal=0` (the default is 1, which is
   what Spark needs).

## 1. Start Spark by hand

F12 → **Scripts** → **spark**.

- [ ] The Spark logo shows with "Finding your games…", then the home screen.
- [ ] The picture is 4:3 and sharp (black bars at the sides on a 16:9 TV).
- [ ] The highlight frame is amber/orange. (If it's light blue, the colors are
      swapped: tell me, and add `export SPARK_SWAP_RB=1` near the top of
      `Scripts/spark.sh` and `spark/spark_boot.sh` as a stopgap.)
- [ ] D-pad moves the amber frame. A opens, B goes back.
- [ ] **All games** lists your games; the numbers look right per system.
- [ ] **Systems** shows only systems that have games.

## 2. Play a game and come back

- [ ] Pick a game, press A: "Starting …" shows, then the game runs.
- [ ] Quit the game back to the MiSTer menu the way you normally would.
- [ ] After a second or two: "Returning to Spark…", then the same list with
      the same game highlighted.
- [ ] The game is now in **Continue playing** on the home screen, and A there
      starts it again.

Try one game per system you have: NES, SNES, Genesis, SMS, Game Boy, GBA,
TurboGrafx-16, PlayStation (.chd and .cue), Atari 2600, Arcade. Note any that
don't start. (Neo Geo: only `.neo` files show up for now; folder romsets come
later. `games/mame` isn't listed; arcade games come from `_Arcade/*.mra`.)

## 3. Leave Spark

- [ ] Settings → **Exit to MiSTer menu** gives you the stock menu.

## 4. Start at boot

1. F12 → Scripts → **spark_autostart**. It should say "Spark at boot: ON".
2. Reboot.

- [ ] The MiSTer menu shows for a moment, then Spark.
- [ ] Reboot again and press **B** while the Spark logo shows: you land in the
      stock MiSTer menu (safe mode).
- [ ] Run spark_autostart again: "Spark at boot: OFF".

Last-resort safe mode: put an empty file named `safe_mode` in
`/media/fat/spark/` and Spark won't start at boot.

## Things that are expected in Stage 1

- Opening MiSTer's own menu (F12 or the controller's menu button) while Spark
  is showing hides Spark. Play anything and quit, and Spark comes back; or
  press F9 on a keyboard.
- No box art, favorites, themes or clock yet (Stage 2).
- How long it takes from power-on to Spark: please time it.
