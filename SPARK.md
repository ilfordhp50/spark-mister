# Spark for MiSTer — project notes

Read this first in every session. Keep it updated as decisions are made.

**Commits and PRs:** don't add any Claude attribution (no Co-Authored-By trailer, no "Generated with Claude Code" footer, no session link).

**When asked to "start Stage 1":** first research how the Zaparoo frontend draws to the MiSTer framebuffer and launches games, recommend Qt vs. SDL2, then build the Stage 1 skeleton (see Stages) with a GitHub Actions build for armv7. Work in small steps the owner can test on the MiSTer.

## What Spark is
A colorful, controller-friendly, "games first" front end for MiSTer FPGA (DE10-Nano). Built by the owner (GitHub: ilfordhp50, also maintains the Ember MeshCore firmware fork). Personal project, public on GitHub as a portfolio piece. License: GPL-3.0.

Design principle (from Hans / 1FPGA): an appliance. Turn it on, press A, you're back in your last game. Games up front, systems and settings secondary.

## Architecture (decided)
- Spark is a **separate app** that runs on top of an **unmodified** official MiSTer install. No fork of Main_MiSTer.
- Starts at boot from MiSTer's startup script, draws its own UI to the framebuffer.
- Target: **640×480 @ 60 Hz (480p60)**, 4:3. Large text, few items per screen, couch distance.
- Runs on the DE10-Nano's ARM Cortex-A9 (armv7). Games run on the FPGA, so Spark never affects gameplay. Spark goes idle while a game runs.
- Launches games by writing an MGL to `/tmp/spark/launch.mgl` and sending `load_core <file>` to `/dev/MiSTer_cmd` (verified: same as Zaparoo Core). Waits for `/tmp/CORENAME` to leave and return to `MENU`, then takes the screen back.
- **Getting on screen with stock Main (decided):** press F9 on a uinput virtual keyboard (Main's console mode, needs `fb_terminal=1`, the default), confirm tty1 is active, send `fb_cmd1 8888 1 640 480`, set tty1 to KD_GRAPHICS, draw into `/dev/fb0`. Controller arrives as keys from Main (A=Enter, B=Esc, X=Space, Y=Tab, L/R=PgUp/PgDn). F12 hands the screen back. Details: `docs/research.md`.
- In-game menu (F12) stays MiSTer's own OSD in this approach.
- **Safe mode is required from day one:** hold a button at boot to skip Spark and land in the stock MiSTer menu.
- **UI toolkit (decided): SDL2 + C++17.** SDL's software renderer + SDL_ttf at 640×480, pixels copied to `/dev/fb0` by Spark. One static armv7 binary, 2.9 MB. Qt rejected (size, start-up, cross-compiling). Zaparoo's frontend turned out to be Rust + Slint (not Qt), PolyForm Noncommercial (can't reuse its code), and needs a forked Main + custom menu core, so it isn't a model for "unmodified MiSTer".
- Code layout: `src/platform_mister.cpp` (fb0, evdev, uinput, Main), `src/platform_desktop.cpp` (SDL window for PC work), `src/platform_headless.cpp` (screenshots/CI), `src/app.cpp` (screens), `src/library.cpp` (systems, scan, recent), `src/gfx.cpp` (drawing).

## Distribution and updates
- Loose files: a `spark/` folder + launcher in `Scripts/` + one line in the startup script.
- Install by dropping `downloader_spark.ini` on the card and running update_all (same as 1Retro), or a zip from GitHub Releases.
- A GitHub Action builds Spark for armv7 on every release and publishes a small database file. update_all picks up new versions, and Spark has a "Check for updates" button reading the same file.
- Later: a ready-to-flash `.img` (Ms. Fusion + Spark), built by a GitHub Action.
- Built-in "Uninstall Spark" option.
- Rough size: app ~3 MB (static SDL2 build), game fingerprint DB 20–50 MB, box art ~15–25 KB per cover at 480p.
- Current install layout: `/media/fat/spark/` (spark, spark_boot.sh, licenses), `/media/fat/Scripts/spark.sh` (run now), `/media/fat/Scripts/spark_autostart.sh` (toggles a line in `/media/fat/linux/user-startup.sh`). Log: `/media/fat/spark/spark.log` (previous run: `spark.log.old`), on the card so it can be read on a PC.

## Stages
1. **Minimum version:** boot into Spark, 480p home screen (Continue playing row + All games / Systems / Favorites / Settings), game list per system from `/media/fat/games/<SYSTEM>`, launch a game with A, safe mode, loading screen.
2. **Basics:** favorites, box art, themes, settings, controller setup, startup options.
3. **Extras, one at a time:** 1Retro, web upload page, RetroAchievements, setup wizard, and the rest of the list.

### Stage 2 status (Dec 2026)
- Works on the owner's MiSTer (first try, no issues): Systems console grid, Controller setup (13 buttons, 8BitDo), Favorites, Themes.
- Systems screen: "Pick a console" grid, 4 across, console pictures embedded from `assets/consoles` (from the mockups; Game Boy Color from the owner's muOS System Facts Previews pack), maker and year under the name; Arcade uses a plain icon (the pack's Arcade picture is a branded Pac-Man cabinet).
- Favorites: X (or Y: Main sends a pad's top button as Tab on some pads) on a game toggles it; a small spark marks it in lists; Favorites tile shows the count and opens the list; `spark/favorites.txt` (system id, path).
- Settings screen (rows with values, ‹ › to change): When Spark starts (Home / All games / Favorites / Last game played), Theme, Start Spark at boot (edits `linux/user-startup.sh` like the script), Box art, Controller setup, Reset controllers, Rescan, Exit, About. Choices in `spark/settings.ini` (unknown keys kept).
- Controller setup: press Up, Down, Left, Right, A, B, X, Y, L1, R1, L2, R2, Start, Select (hold any button 2 s to skip one), then "Try it out" (buttons light up; Start saves, hold B to start over, keyboard Esc cancels). The first press picks the controller. Layouts in `spark/controllers.ini` by vendor:product. Once a connected controller has a layout, Spark reads all controllers itself (others get the usual evdev layout) and ignores Main's keys; held directions and L/R repeat. Sticks and hats count as directions (half-way threshold). Emergency reset: holding the physical Select + Start (BTN_SELECT + BTN_START, read raw, whatever the layout says) for 3 s on a controller removes its layout. A right stick is detected from the axes the pad really has: RX/RY, or Z/RZ resting in the middle (8BitDo and other D-input pads); Z/RZ resting at one end are triggers.
- In-game hotkeys (Settings > Hotkeys in games): while a core runs, Main grabs every controller (EVIOCGRAB), so Spark can't read them. Instead Spark writes its combos into Main's advanced button maps, `config/inputs/<CORE>_advanced_input_<vid>_<pid>_v1.map` (32 x 24-byte advancedButtonMap: input codes = raw evdev codes, hats/axes as KEY_EMU + axis*2 + max; output codes <= 256 = keyboard keys). Defaults: Select+R1 = Alt+F1 (save state slot 1), Select+L1 = F1 (load), Select+R2/L2 = slot 2, Select+Start = F12 (MiSTer's menu). Save/load go only to cores with MiSTer's savestate_ui (SNES, NES, GAMEBOY, GBA, SMS, PSX, N64, SGB); F keys mean other things elsewhere (Genesis F1 = region), so other cores get only the menu combo. Written for connected controllers and any Main has `input_<id>_v*.map` files for, at start and before each launch, only when the bytes change. The player's own advanced entries are kept; turning hotkeys off removes only Spark's (and files left empty). Combos are stored by button name in `spark/hotkeys.ini` and translated per controller through its Spark layout, else the usual Linux codes. Rig: Select+R1 during a GBA game reaches the core as Alt+F1 (sim logs PS/2 bytes); F12 can't be checked in the rig. Main can also do volume (KEY_VOLUMEUP/DOWN/MUTE) the same way: not offered yet. The setup drawing moves its sticks with the real ones (lit when moved, amber when clicked); right-stick motion is never taken as a setup answer. The right stick up/down pages game lists (as L1/R1), read by Spark itself even without a layout, since Main sends no keys for it.
- Box art: downloaded in the background with curl from GitHub's copy of the libretro collection (`raw.githubusercontent.com/libretro-thumbnails/<System with _>/master/Named_Boxarts/<file name>.png`; links in that repo come back as the target's name and are followed), falling back to thumbnails.libretro.com on a network error. Also tries the name cut after the first `(...)` and "The X" as "X, The". Saved in `spark/boxart/<system id>/`; not-found names in `spark/boxart/not-found.txt`. Paused while a game runs; stops after 3 network failures; falls back to `curl -k` if the MiSTer's certificates don't work. The log shows the first 5 URLs and curl's result; Settings → Box art shows found / not in the collection / last network error. Decoded (stb_image) and shrunk on a worker thread. Shown on Continue playing cards and in a preview panel next to game lists. `SPARK_ART_BASE` overrides the server (tests). Neo Geo `.neo` names and arcade MRA names may not match libretro's.
- First hardware try (Dec 2026): 0 downloaded from thumbnails.libretro.com, cause unknown (no log yet) → switched to the GitHub copy.
- ScreenScraper (the owner asked for an account area): account in `spark/screenscraper.ini` (Spark writes an empty one to fill in); Settings → ScreenScraper shows the state (Not set up / Signing in / username + lookups left / Login failed / Busy / Limit reached / Can't connect / Not available = no developer key) and A signs in again. Used only for games libretro doesn't have: `jeuInfos.php` with systemeid, romnom (arcade: the MRA's setname + .zip) and romtaille, picks box-2D (then flyer) for the game's region, downloads with maxwidth/maxheight 400. Spark's developer key: CMake `SPARK_SS_DEVID`/`SPARK_SS_DEVPASSWORD` (CI secrets `SS_DEVID`/`SS_DEVPASSWORD`) or devid=/devpassword= in the ini. Not requested yet. Setup steps: `docs/screenscraper.md`. Tested against `tools/ss-mock.py` (`tools/test-screenscraper.sh`, in CI), not the real API.
- Themes: Midnight Amber, Deep Ocean, Neon Arcade, Phosphor, Daylight (palettes from the theme mockup), applied at once.
- Rig scenario `controller-setup` checks a swapped A/B layout on the real Main.
- Controller setup drawing: one front view with L1/L2 and R1/R2 along the top. A modern pad (grips, sticks) when the controller reports a right stick (ABS_RX/ABS_RY), else a SNES-style pad; the modern one until the first press says which. the owner picked "A and B, auto" from three mockups. Instructions in a panel on the right.
- Box art downloads work on the owner's MiSTer (GitHub copy of the libretro collection). Not done yet: per-system theme/accent options; more controller buttons (Select, L2/R2) aren't used by Spark yet.

### Stage 3 status (Dec 2026)
- Box art finder (built, not yet tried on hardware; asked for by the owner, Dec 2026): Settings → Appearance → Box art cycles Off / On / Best guess (`art_guess=1`). The collection's names per system come from GitHub's API (`/repos/libretro-thumbnails/<repo>/git/trees/master`, then the Named_Boxarts tree; `SPARK_INDEX_API` for tests), else libretro's own folder listing; kept in `spark/boxart/names-<system>.txt` for 30 days. Matching (`src/artmatch.cpp`): title before the first (tag), lower case, & = and, "the" dropped, II = 2, words + letter triples; region of the game first, betas/protos/hacks last. Best guess (after the normal downloads): only the same tidied title (any region/revision), or a very close one with nothing else near; logged in `guessed.txt`, tried names in `guess-tried.txt`. TV: Select on a game (Spark reads the pad's Select itself: Main sends no key for it; keyboard S) opens the finder: names like the game's, a preview of the highlighted one (downloaded to `boxart/.preview/`), A uses it, X = no box art (`cleared.txt`: never fetched or guessed again). Upload page: an ART button on every cover, "Only games without box art" filter (`/api/art/missing`), a dialog with suggestions and search (`/api/art/suggest?path=&q=`, previews load straight from the collection), pick (`/api/art/pick`), your own picture (made a PNG ≤512 px in the browser, `/api/art/upload?path=`), No box art (`/api/art/clear`). Tests: `tools/test-artmatch.sh`, `tools/test-artfinder.sh`, rig scenario `art-finder.sh` (CI).
- Composed box art (built, not yet tried on hardware; asked for by the owner, Dec 2026, after the box mix layout from antiKk's muOS-Artwork, https://github.com/antiKk/muOS-Artwork, credited in the README): Settings → Appearance → Box art style, With cartridge (default, `art_style=composed`) or Box only (`plain`). `src/artcompose.cpp` lays out the box (bottom-right at 80%/95%, 80% size), a round region flag (top-right at 85%/5%, 20%) and the system's cartridge (35%) or disc (60%) at the bottom right, like the XML the owner sent. Spark draws the cartridges itself (NES, SNES, Genesis, SMS, GB, GBC, GBA, HuCard, Neo Geo, 2600; a disc for PS1; none for Arcade) with the game's cover as the label; the flag comes from the file name's region (USA first, then Europe, then Japan; none = a globe). Composed in the decode thread at 256×192, ~80 ms per picture under qemu-arm. Home: Continue playing cards show the picture large with the game's name under it (both styles). Game lists: a wider picture panel when composed. Later: real cartridge/disc photos from ScreenScraper once Spark has a developer key; composed covers on the upload page. Test: `tools/test-artcompose.sh` (CI).
- Game details (built, not yet tried on hardware; asked for by the owner, Dec 2026): `src/metadata.cpp`. Sources: libretro-database's `metadat` tables (releaseyear, genre, developer, publisher, maxusers; `SPARK_META_BASE` for tests), downloaded per system and kept in `spark/meta/libretro-<system>.tsv` for 30 days (an empty one when the database has nothing for a system; Arcade skipped); and Skraper/EmulationStation `gamelist.xml` (desc, genre, releasedate, developer, publisher, players) from `spark/meta/<system>.xml` or a `gamelist.xml` in any folder with games, which wins where both have a field. Matched by file name, then by tidied title (same region first, betas last). TV: Y on a game (lists and Continue playing) opens the details screen: picture, facts, the description (Up/Down scroll), A play, X favorite, B back; game lists show "1994 · Action · 1 player" under the picture. X = Space and Y = Tab from Main (the pad's left and top buttons); with Spark's own controller layout they're whatever setup said. Upload page: Game details section (`/api/details`, `/api/details/upload?system=`, `/api/details/remove`). Tests: `tools/test-metadata.sh`, `tools/test-web.sh`, rig scenario `favorites.sh` (Y).
- Game details on hardware (Dec 2026): libretro facts work on the owner's MiSTer. Background status line on every screen ("Box art · …" / "Game details · …"), Settings > Library > Game details count ("2,412 of 2,803", A looks again), "Games with details" on the upload page. Settings > Network shows live network activity (in/out from /proc/net/dev each second, last minute, totals).
- Descriptions from Wikipedia (built, not tried on hardware): `src/wiki.cpp`. On opening a game's details with no gamelist description, searches en.wikipedia.org (`generator=search`, "<title> video game", extracts + short description; `SPARK_WIKI_BASE` for tests) and takes the first page about a video game with the same name (exact first, then a subtitle on one side) that mentions the game's console. Kept in `spark/meta/wiki-<system>.tsv` (empty text = nothing found; not saved when offline). Credited "From Wikipedia · CC BY-SA" under the text. Settings > Library > Descriptions from Wikipedia. Tests: `tools/test-wiki.sh`.
- Polish (built Dec 2026, from mockups the owner approved): details screen without a description uses a tall picture with the facts stacked beside it; Continue playing cards are centred, pictures on one line, with "13 h · Tuesday" under the name and long names scrolling on the focused card; L2/R2 jump by letter in game lists (an A-Z strip replaces the scroll bar in long lists, the letter shows big for a moment); search (Start on Home or a game list): on-screen keyboard, top 3 results as you type, Start or Down for the full list; screensaver (Settings > Appearance: Off / 3 / 5 / 10 min, default 5; `SPARK_SAVER_AFTER` seconds for tests): a recent or favorite game's box art big, others faded around it, the next every 15 s, any button wakes it without acting. Main sends no keys for L2, R2 or Start in the menu, so Spark reads them from the pad. Rig scenario `letters-search.sh`.
- Screensaver styles (built Dec 2026, from mockups the owner approved): Settings > Appearance > Screensaver style: Slideshow (one game drifting slowly closer over a dark blurred glow of its cover, 15 s each), Cover wall (plain covers in five slowly scrolling columns, dimmed, one lit every 8 s with its name), Clock (time and date, only once the MiSTer has the time from the network, with the last played game), or Mix (each for two minutes). Screensaver games: Mixed, Recent, Favorites or one system. A plays the game shown; any other button only wakes Spark. After 30 minutes it goes black. The clock uses the MiSTer's time zone (UTC unless set).
- Upload page (built, not yet tried on hardware): web server inside Spark (`src/web.cpp`, page `assets/web/index.html` embedded), port 80 (8080 if taken; `SPARK_WEB_PORT` for tests), PIN in `spark/web.ini` (shown in Settings → Upload page; 10 wrong PINs = 1 minute lockout). Upload = raw POST with X-Spark-Name, streamed to `spark/uploads/` then moved: by extension (unique ones), `.mra` → `_Arcade`, zips by what's inside (no known files → ask: `games/mame` / Neo Geo / …), `.bin` by CD sync (PSX), a .cue naming it (PSX), "SEGA" at 0x100 (Genesis), else ask (Atari 2600 saves as .a26). BIOS by name (boot.rom by size: 512 KB PSX, 16 KB GBA; scph1001/5501/7001/101.bin and gba_bios.bin saved as boot.rom; Neo Geo files). BIOS check list (PSX, GBA optional, Neo Geo). ScreenScraper account form (writes `screenscraper.ini`, keeps devid lines, Spark signs in again). Uploads refused while a game runs; rescan afterwards. Settings → Upload page on/off shows the address and PIN. "Your games" on the page: a grid of systems (console pictures from `/api/console`, game counts, plus "All games"); a system opens its games as covers (box art from `/api/art?path=` for games in the list, else a colored tile) with an A–Z jump bar; search covers all systems (first 400 shown); tap covers to select (or "Select all N") and Remove selected (one request with "paths"; the answer lists what failed); only paths in Spark's list can be removed; a .cue goes with its tracks (and its folder if empty), a game inside a zip removes the zip (the page says how many games are in it), box art removed too; saves stay. Network section: the MiSTer's rx/tx per second from `/proc/net/dev` (all interfaces but lo, sampled each second, last 60 kept; `/api/net`), a 1-minute graph, "Now" (uploads with speed and time left, box art downloading, game running), and a speed test (`GET /api/speed?bytes=` streams zeros, `POST /api/speed` discards; 16 MB down, 8 MB up). Uploads show speed and time left. Saves section: `saves/` and `savestates/` (3 levels), newest first, search + system (folder) filter, a download per file (`/api/file?pin=&path=`, only under saves/ or savestates/, no `..`), and "Download all saves / save states" as a zip (stored, not compressed; `/api/saves.zip?kind=&folder=`); the PIN goes in the URL for these, since a browser download can't send headers. Restoring saves by upload: later. Test: `tools/test-web.sh` (CI).
- Activity (built, not yet tried on hardware): `src/activity.cpp`. A session starts when the core is running a game (Spark's own launch: game path + title; from MiSTer's menu: only the core, from /tmp/CORENAME matched to a system's rbf) and ends when Main is back in the menu. Kept in `spark/activity.tsv` (start, seconds, system id, path relative to the SD root, title; tab-separated, one line per session); sessions under 10 s are dropped (`SPARK_MIN_SESSION` for tests). While a game runs, `spark/activity.open` is rewritten every 2 minutes, so a power-off mid-game is finished at the next start. Durations use the monotonic clock and start = wall clock at the end - duration (the MiSTer may get the date from the network late); starts before 2020 count as "date unknown" (totals only). TV: Home has five tiles now (All games, Systems, Activity / Favorites, Settings, so the old paths to Favorites and Settings still work); the Activity screen shows this week, all time, games played, most played, last 7 days and by system; game lists show "N h played" under the picture. Upload page: Activity section (`/api/activity`: all sessions + system names/colors) with 7 days / 30 days / year / all time, totals, a 6-month day grid, most played, by system, recent sessions, and a CSV download (made in the browser). Test: `tools/test-activity.sh` (CI).
- Updates (built, not yet tried on hardware): `src/updates.cpp`. Release workflow (tag `v<version>`, must match CMakeLists) attaches every file and writes `spark_db.json` (MiSTer Downloader format, db_id `spark_mister`, md5 per file) + `spark_version.json` to the `db` branch (`tools/make-db.py`). Settings → Updates: check, what's new (tag message), install (all files downloaded as `.new`, md5-checked, then renamed, Spark last), restart (forks `spark_boot.sh` after 3 s, then leaves to MiSTer's menu). Settings → Update with update_all adds/removes the `[spark_mister]` section in `downloader.ini`. Settings → Uninstall Spark (with a confirmation). Test: `tools/test-updates.sh` (CI). Steps for the owner: `docs/releases.md`. Version is now 0.2.0 (not tagged yet).

### Stage 1 status (Dec 2026)
Tested on the owner's MiSTer (8BitDo receiver, 2803 games in 11 systems). Test plan: `docs/testing-stage1.md`.
- Works on hardware: drawing (4:3, colors correct), launch and return (PSX, SNES, Arcade), Continue playing, B (Main sends no Esc for the 8BitDo's B: Spark reads the pad and falls back after 150 ms), start at boot, Home → game from MiSTer's menu → back to Spark, Home when started from Scripts (Spark reloads menu.rbf first, since Main ignores OSD keys while a script holds tty2).
- Fixed: freeze when a script ran while Spark was hidden behind MiSTer's menu. Spark now notices (VT change or Main grabbing input), releases the framebuffer and waits; a newer Spark asks an older one to stop (SIGTERM).
- Log: `spark/spark.log` (+ `.old`) on the SD card, fsynced.
- Game list cached in `spark/games.cache`: home screen after the 1.5 s splash, rescan in the background, applied only when no game list is on screen.
- Test rig: `tools/mister-sim` runs the real Main on a pretend FPGA in an ARM VM; scenarios for boot → game → return, Scripts → menu button, script while hidden. Runs in CI.
- Done: splash with safe-mode window (B), 480p home (Continue playing row of 3 + All games / Systems / Favorites (placeholder) / Settings), lists per system and all games (zips read, region tags dimmed), launch via MGL, "Starting…" + "Returning to Spark…", back to the same game in the list, recent.txt, Settings (Rescan, Exit to MiSTer menu, About), autostart toggle, `safe_mode` file, crash wrapper (`spark --release` hands the screen back with F12), single-instance lock, CI build + QEMU smoke test + screenshots, release zip on `v*` tags.
- Systems: NES, SNES, Genesis, SMS, GB, GBC, GBA, TG16, PSX (.cue/.chd), Neo Geo (.neo only), Atari 2600 (via Atari7800 core + setname, per Zaparoo's catalog — check on hardware), Arcade (`_Arcade/*.mra`).
- Known gaps: Neo Geo folder/zip romsets; `games/mame` not used (arcade = MRAs); Settings → Exit to MiSTer menu closes Spark until the next boot or Scripts → spark; no clock.
- To check on hardware: framebuffer pixel format (Spark reads it from the driver), boot timing, the F9 retry loop at boot, Atari 2600 core choice.

- Refresh (built Dec 2026, the owner asked): Settings > Appearance > Find missing box art forgets the not-found lists (libretro, ScreenScraper, best guesses; "No box art" choices stay) and downloads again for every game without art, even after Spark gave up as offline. Settings > Library > Refresh game details downloads libretro's tables again (ignoring the 30-day cache), rereads gamelist.xml files, and forgets Wikipedia "no page" answers so they're looked up again on Y.
- Next time (the owner): upload your own box art for a game (from the upload page; converted to what Spark needs).
- On hold (the owner, Dec 2026: waiting for a second Bluetooth dongle to test with): two-player support. MiSTer already numbers players by first button press in a game and remembers them across cores; `PLAYER_n_CONTROLLER` in MiSTer.ini pins a pad to a player by id, sysfs path or unique id (input.cpp). Planned, mockups first: (1) a "New controller: set it up?" prompt for pads Spark has no layout for; (2) Settings > Controllers > Players: list connected pads with P1/P2..., press a button to claim a slot, saved as PLAYER_n_CONTROLLER lines (back up MiSTer.ini first, change only those lines); (3) a 2P mark in game lists, a 2+ players filter, and who-is-P1/P2 before a multiplayer game starts.

## Integrations (research done)
- **1Retro cloud saves:** use `/media/fat/Scripts/1retro-mister` (Hans confirmed). Link URL = `https://device.1retro.com/<device code>`. Spark draws the QR code and shows the code in big letters. Codes expire after **15 minutes** (show a countdown + "Get a new code"). JSON output isn't there yet; Hans says it's easy to add. Logs: `/media/fat/1retro/daemon.log`. Free tier: 50 MB, 5 devices. **First step:** run `1retro-mister --help` over SSH and send the output to Hans.
- **RetroAchievements:** odelot's fork (`odelot/Main_MiSTer` + modified cores), experimental. Stock cores silently disable RA, so both can coexist → on/off switch with a clear "experimental, modified cores" notice and confirmation. Casual mode by default; hardcore blocks save states on most cores. Credentials in `retroachievements.cfg` (plain text) → enter them from the web upload page. Popup options: position, sound, progress popups; F6 shows the list. Save-state compatibility between modified and stock cores is untested.
- **Box art:** libretro thumbnails first (free, no account), then update_all's Game Artwork DBs, then ScreenScraper (optional, needs an account). Resize to Spark's size in the background.
- **mister-fpga-blitter** (gmcnaught): FPGA 2D compositor at 320×240. Not used now; maybe for a future "smooth mode".

## the owner's setup
- DE10-Nano MiSTer with an SDRAM board, 256 GB SanDisk Ultra card, fresh Ms. Fusion install + update_all (Main v261203, Linux v260912).
- Games in `games/<SYSTEM>`: PSX (CHDs, boot.rom/boot1.rom/boot2.rom), SNES, NES, Genesis, SMS, GAMEBOY, GBA (boot.rom), TGFX16, NeoGeo (BIOS extracted), ATARI2600, mame.
- Controller: 8BitDo (SNES style). Keyboard available.
- Network: TP-Link Archer T2U Nano (AC600) arriving 2026-12-11 → F12 → Scripts → wifi.
- The MiSTer clock currently shows UTC (fix: time zone setting, item 18).

## Design references
- Mockups canvas (13 screens, 1280×720 concepts + a 480p home): https://claude.ai/artifact/K5gNxdSUcQkh9EhWEdaQgT
- Look: dark navy (#0D0E1A), panels #161829/#1D1F36, lines #2A2D48, amber accent #FFB547, Inter + Silkscreen ("Spark" wordmark with a 4-point spark icon). Themes: Midnight Amber, Deep Ocean, Neon Arcade, Phosphor, Daylight.
- the owner's own system icons (muOS-style pack) are available for the Systems screen.

## Full to-do list
Controller fixes
• Bigger text for couch distance (18 px minimum at 720p)
• Same X/Y actions on every screen (Y = search, X = favorite)
• On-screen keyboard for search
• Clearer two-pane settings (Right = into options, B = back)
• Done: Settings in groups (the owner, Dec 2026): Appearance (Theme, Systems view, Box art, later Theme maker) · Start-up (When Spark starts, Start at boot) · Controllers (Controller setup, Reset controllers, Hotkeys in games) · Network (Upload page, ScreenScraper) · Library (Rescan games, later hidden systems/folders) · System (Updates, Update with update_all, About, Exit to MiSTer menu, Uninstall)
• Done: Systems view option (the owner, Dec 2026): "Icons" (the console picture grid, default) or "List" (a plain list of systems with game counts), in Settings > Appearance
• Hold-to-Home shortcut from anywhere, in-game too

Quitting
• Quit to menu lands back in the game list, same game highlighted
• "Returning to…" message while it switches (mockup 7)

New screens and features
1. Friendly error screens (missing BIOS, empty game folder)
2. Visual controller setup with a button test (mockup 10)
3. Disc picker for multi-disc games
4. Recently played history
5. Custom collections (RPGs, Party games…)
6. Updates screen with progress bar and what's new
7. Box art screensaver
8. Library settings: "Hide empty folders" toggle (hides systems with no games) + "Choose folders to hide" checklist
9. Controller settings: Global controls (main layout + button test) and Per-system controls (Using global / Custom, Reset to global); in-game Controller buttons jumps to that system's page (mockup 9)
10. Web upload page: drag and drop games from a phone or PC, auto-sorted into the right folder, BIOS detection, auto-detects the system (file type, inside zips, header, arcade name match, fingerprint) and only asks when it truly can't tell, PIN protected (mockup 11)
11. 1Retro cloud saves, built in: one "Turn on cloud saves" button installs 1Retro (no ini files), shows a QR to link, turns on sync. Settings → Cloud saves (link status, Sync now, background sync, sync at boot, screenshots, link/sign out) using 1Retro's own tool; quitting a game waits for the save to sync (mockups 12 and 7)
   • Hans: 1retro-mister is the right tool. JSON output is still to come; link URL is device.1retro.com/<device code>; Spark draws the QR code and shows the code in big letters. Codes expire after 15 minutes: show a countdown and a "Get a new code" button
   • This weekend: once online, SSH in and run /media/fat/Scripts/1retro-mister --help, then send the output to Hans

Ideas from Hans (1FPGA): games first, like an appliance
12. First-run setup wizard: Wi-Fi, pick your systems, scan the SD card for games
13. Startup options: start in the game library, resume the last game, or a specific game
14. Custom shortcuts: controller combo for the menu (e.g. L2 + L1), resume last game, per-game quick launch
15. One entry per game when you have several versions (USA, Japan…), pick the version inside
16. Game tags from the game database (2-player, RPG…) to filter by
17. Network settings in the menu: pick Wi-Fi, see the IP address, quick speed test
18. Automatic time and time zone (the MiSTer clock currently shows UTC)
19. Menu text size setting

Box art
20. Built-in box art downloader: uses each game's fingerprint, pulls from libretro thumbnails first (free, no account), then update_all's artwork databases, then ScreenScraper as an optional extra (needs your free account). Downloads in the background and shrinks each image to Spark's size

Startup
21. Spark loading screen: logo with a small spinner while Spark starts, plus a matching Spark wallpaper set as MiSTer's own background so the first second or two already looks like Spark
22. Safe mode: hold a button at boot to skip Spark and land in the stock MiSTer menu, so a crash or bad update never locks you out

Extras
23. Play time tracking: how long you've played each game, shown with the Continue playing row
24. Settings backup: save and restore themes, shortcuts and favorites, e.g. when swapping SD cards
25. RetroAchievements: an on/off switch using odelot's RetroAchievements fork. Turning it on shows a clear notice first: it uses modified cores and is experimental, and you confirm before anything changes. Stock cores stay on the card, and turning it off switches back to them. Unlock pop-ups show in-game; Spark adds a sign-in button and shows badges and unlock progress on each game
   • Default to casual mode; hardcore is an opt-in (it blocks save states on most systems, by design)
   • Test save states and saves between modified and stock cores before trusting them; mention it in the notice
   • Sign-in (username + password) entered from the web upload page, not the controller; explain it's saved on the card
   • Pop-up settings in Spark: position (left/center/right), unlock sound, progress pop-ups; F6 shows the achievement list
   • Hardcore: NES, SNES, Mega Drive, N64, PS1, Master System, Game Boy/GBC, GBA. Casual only: Neo Geo, Atari, Saturn

Install and updates
26. Install options: loose files first (a spark/ folder + one startup line), installed by dropping downloader_spark.ini on the card and running update_all, or from a zip on GitHub Releases. Later: a ready-to-flash .img (Ms. Fusion + Spark) that boots straight into Spark, built automatically by a GitHub Action
27. Updates from GitHub: a GitHub Action builds Spark on every release and publishes a small database file; update_all picks up new versions automatically, and Spark has its own "Check for updates" button that reads the same file. Built-in "Uninstall Spark" option in settings

Themes (the owner, Dec 2026)
28. Theme maker: the player makes their own theme on top of the built-in ones.
   • Colors: pick their own background, panels, text and highlight (accent) colors, with a live preview; saved as a named theme next to the built-in five
   • Wallpaper: upload a picture that sits faded behind the panels; opacity adjustable (e.g. 0–100 %, default low so text stays readable)
   • Per screen or per system: one wallpaper for the menus (Home, Settings…) and optionally one per system (the SNES list gets an SNES wallpaper), falling back to the menu one
   • Size: the player can adjust the picture's width, height and position (crop/fit), with the suggested size shown: 640×480 (Spark's screen, 4:3); bigger pictures are scaled down
   • Conversion: whatever is uploaded (JPG, PNG, WebP, GIF…) is converted to the format and size Spark draws, so the player never has to. Easiest done on the upload page (the browser can crop, scale and re-encode before sending), with Spark checking the result
   • Where: on the upload page (picking pictures and colors is easier on a phone or PC), with on/off, opacity and choosing between saved themes also on the TV
   • Notes: wallpapers are full-screen images in memory (about 1.2 MB each at 640×480), so load only the ones on screen; keep text contrast readable (maybe darken behind lists automatically)


## Open questions
- ~~How Zaparoo's frontend draws and launches~~ → answered in `docs/research.md` (approach reusable, code not: license).
- ~~Qt vs. SDL2~~ → SDL2 + C++.
- Output of `1retro-mister --help`.
- Hardware results of Stage 1 (see the test plan).
