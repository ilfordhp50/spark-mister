# Spark

A colorful, controller-friendly, games-first front end for
[MiSTer FPGA](https://github.com/MiSTer-devel). Turn it on, press A, and you're
back in your last game.

Spark runs on top of an **unmodified** MiSTer install: it's one small program
in `/media/fat/spark/` that draws its own 480p screen and asks MiSTer to load
games. The MiSTer's own menu (F12) is still there in every game.

> Stage 1 (tested on a MiSTer): home screen, Continue playing, game lists per
> system, launching, coming back after a game, safe mode.
> Stage 2 (tested on a MiSTer): favorites, settings and startup options,
> controller setup, themes and box art.
> Stage 3 (in testing): the upload page (add and remove games, BIOS files,
> saves download, network activity), updates, play-time activity, box art
> with cartridges, game details, search, letter jumps and the screensaver.
> See [SPARK.md](SPARK.md) for the plan.

## Screenshots

These are Spark's real 640×480 screens, drawn by the program itself from a
pretend SD card. On the MiSTer they're scaled up and shown in 4:3.

The covers in them are stand-ins made for the screenshots (a title on the
system's colour), so no real box art is copied here. On a MiSTer, Spark
downloads the real covers and draws them the same way: the box, a flag for
the game's region, and the system's cartridge or disc. Play history and
game details are made up too.

| Home | All games |
| --- | --- |
| ![Home screen: Continue playing with box art, play time and when, then six tiles: All games, Systems, Activity, Favorites, Settings, Radio; the radio playing in the bottom bar](docs/screenshots/home.png) | ![All games, with a system badge on each game, the selected game's box art with its cartridge, and an A–Z strip](docs/screenshots/all-games.png) |
| **Systems** | **One system** |
| ![Pick a console: a card with a picture for each system that has games](docs/screenshots/systems.png) | ![Super Nintendo game list, with favorites marked](docs/screenshots/snes.png) |
| **Game details** (Y on a game) | **Game details without a description** |
| ![Super Metroid's details: box art, genre, developer, play time and a description that scrolls](docs/screenshots/details.png) | ![Advance Wars: a large picture with the year, genre, developer, publisher, players and play time beside it](docs/screenshots/details-tall.png) |
| **Search** (Start) | **Jump by letter** (L2/R2) |
| ![Search: an on-screen keyboard with results as you type](docs/screenshots/search.png) | ![A game list jumping to the letter C, shown big for a moment](docs/screenshots/letters.png) |
| **Activity** | **Favorites** |
| ![Activity: play time this week and all time, most played games, the last 7 days and time per system](docs/screenshots/activity.png) | ![The Favorites list](docs/screenshots/favorites.png) |
| **Settings** (in groups) | **Settings → Appearance** |
| ![Settings in six groups: Appearance, Start-up, Controllers, Network, Library, System](docs/screenshots/settings.png) | ![Appearance: theme, Systems view, box art, box art style, Find missing box art and the screensaver](docs/screenshots/appearance.png) |
| **Systems as a list** | |
| ![Systems shown as a plain list with game counts](docs/screenshots/systems-list.png) | |
| **Radio** | **Settings → Network** (radio during games) |
| ![Radio: a list of stations, and the one playing with a LIVE tag, the song, moving bars and the volume](docs/screenshots/radio.png) | ![Network: the upload page, ScreenScraper, Discord status and Radio during games, with live network activity](docs/screenshots/network.png) |
| **Controller setup** (pad with sticks) | **Try it out** (SNES-style pad) |
| ![Controller setup on a pad with sticks: buttons already set are green, R1 is being asked for](docs/screenshots/controller-setup.png) | ![Trying out the layout on a SNES-style pad (no sticks), with the pressed button lit](docs/screenshots/controller-try.png) |

**Screensaver** (Settings → Appearance): slideshow, cover wall or clock, or a
mix of the three. A plays the game shown. While the radio plays, each style
shows the station, the song and how long you've been listening, with moving
bars (here with a pretend station).

| Slideshow | Cover wall | Clock |
| --- | --- | --- |
| ![Screensaver slideshow: one game large over a soft glow of its colours, with the radio playing at the top left](docs/screenshots/saver-slideshow.png) | ![Screensaver cover wall: dimmed covers in scrolling columns, one lit with its name, with the radio playing at the top left](docs/screenshots/saver-wall.png) | ![Screensaver clock: the time and date with the last game played, and the radio playing underneath](docs/screenshots/saver-clock.png) |

**Themes:** Deep Ocean, Neon Arcade, Phosphor and Daylight (Midnight Amber is above).

![The home screen in four other themes](docs/screenshots/themes.png)

### The upload page

Open the MiSTer's address in a browser on your phone or PC (Settings → Upload
page shows it, with a PIN). It's split into sections: Home, Games, Box art &
details, Saves, Radio, Activity, Network and Accounts, in a menu on a computer
and as tabs on a phone. Home shows the last game played (or the one running),
the radio, the box for adding games, and the SD card. The Radio section shows
the station and song playing on the TV, with play, stop, next, favorite and
volume. Screenshots from a pretend SD card with made-up saves, play history and
radio songs.

**Your accounts:** ScreenScraper (more box art) and TheGamesDB (descriptions and
details) are used under your own free accounts. Sign in to ScreenScraper and
paste your TheGamesDB API key in the upload page's "Your accounts" section; they
stay on the MiSTer's SD card.

| Home | Radio |
| --- | --- |
| ![Home: the last game played, the radio playing with Stop, the box for adding games, totals and the SD card](docs/screenshots/web-home.png) | ![Radio: the song and station playing on the TV with stop, previous, next, favorite and volume; the stations, each with Play and a star](docs/screenshots/web-radio.png) |
| **Your games** | **One system** |
| ![Your games: a card for each system, with its console picture and game count](docs/screenshots/web-systems.png) | ![A system's games as covers with an A–Z bar; tick several and remove them together](docs/screenshots/web-games.png) |
| **Game details** | **Network** |
| ![Game details: add a Skraper gamelist.xml for a system, and see how many games have details](docs/screenshots/web-details.png) | ![Network: live download and upload speed, a one-minute graph, what's happening now and a speed test](docs/screenshots/web-network.png) |
| **Saves and save states** | **Activity** |
| ![Saves and save states: download one, or all of them as a zip](docs/screenshots/web-saves.png) | ![Activity: play time by range, a 6-month day grid, most played and time per system](docs/screenshots/web-activity.png) |

## Try it

1. Get `spark-X.Y.Z-mister.zip` from the latest **Build** run (Actions tab) or a
   release, and unzip it at the root of the SD card.
2. On the MiSTer: F12 → Scripts → **spark**.
3. To start Spark at boot: F12 → Scripts → **spark_autostart** (run it again to
   turn it off). Press **B** while the logo shows to get the MiSTer menu instead.

Games are read from `/media/fat/games/<SYSTEM>` (zips included) and arcade
games from `/media/fat/_Arcade/*.mra`.

Step-by-step checks: [docs/testing-stage1.md](docs/testing-stage1.md).

## Build

On a PC, for development (Ubuntu: `sudo apt install cmake g++ libsdl2-dev libsdl2-ttf-dev`):

```bash
cmake -S . -B build/desktop && cmake --build build/desktop -j
tools/make-fake-sd.sh /tmp/fakesd
build/desktop/spark --root /tmp/fakesd
```

Keys: arrows, Enter = A, Esc = B, Page Up/Down = L/R.

For the MiSTer (Ubuntu: `sudo apt install g++-arm-linux-gnueabihf`):

```bash
cmake -S . -B build/mister -DSPARK_PLATFORM=mister -DCMAKE_TOOLCHAIN_FILE=cmake/armhf-toolchain.cmake
cmake --build build/mister -j
tools/package.sh build/mister out/
```

That downloads and builds SDL2 and SDL2_ttf as static libraries, and gives one
self-contained ARM binary. GitHub Actions does the same on every push and
attaches the zip to releases (push a `v*` tag).

Screenshots without a screen: `spark --headless --root DIR --keys "a,down,shot:list.bmp"`.

## Radio

The **Radio** tile on Home plays internet radio while you browse: game music
stations from Rainwave, a few SomaFM stations, and your own, added on the
upload page. Spark downloads the stream and plays it with `mpg123`, which comes
with MiSTer's Linux, so nothing needs installing. Only MP3 streams play.
The radio stops while a game runs and comes back after; Settings → Network →
Radio during games keeps it playing instead.

## Discord status

Spark can show what you're playing in your Discord status, like
"Playing MiSTer FPGA · Super Metroid · Super Nintendo". Discord only lets
programs on the same computer set your status, so a small helper runs on
your PC (Windows) and asks Spark what's playing.

1. On [discord.com/developers/applications](https://discord.com/developers/applications),
   click **New Application** and name it **MiSTer FPGA** (the name shows after
   "Playing"). Copy its **Application ID**.
2. Optional: under **Rich Presence → Art Assets**, add a picture named `mister`.
   It's used when a game has no box art.
3. On the MiSTer: Spark → Settings → Network → **Discord status** → On.
4. On your PC: download `spark-discord-windows.zip` from the latest release,
   unzip it, and fill in `spark-discord.ini`: the MiSTer's address (Settings →
   Upload page shows it) and the Application ID.
5. Start `spark-discord.exe` with Discord open. Leave its window open, or put a
   shortcut to it in your Startup folder.

The source is in [tools/discord](tools/discord). It only reads Spark's
"now playing" address; it never asks for your Discord login.

## How it works

See [docs/research.md](docs/research.md). In short: Spark presses F9 on a
virtual keyboard so MiSTer Main shows the Linux framebuffer, draws into
`/dev/fb0`, reads the controller as the keys Main sends, and starts games by
writing an `.mgl` file and sending `load_core` to `/dev/MiSTer_cmd`. When
`/tmp/CORENAME` says `MENU` again, the game is over and Spark comes back.

## Credits

- The "With cartridge" box art layout (box, region flag, and the cartridge or
  disc in front) follows the box mix layout from
  [antiKk's muOS-Artwork](https://github.com/antiKk/muOS-Artwork). Spark draws
  its own cartridges, discs and flags; no files from that project are included.
- Box art comes from the [libretro-thumbnails](https://github.com/libretro-thumbnails)
  collection, downloaded on your MiSTer.
- Game details (year, genre, developer, publisher, players) come from
  [libretro-database](https://github.com/libretro/libretro-database), downloaded
  on your MiSTer. Descriptions come from your own Skraper `gamelist.xml` files,
  from [TheGamesDB](https://thegamesdb.net) (with an API key), or from Wikipedia.
- Console pictures in the Discord status come from this repository's
  `assets/consoles` folder.

## License

GPL-3.0-or-later. Fonts: Inter and Silkscreen (SIL Open Font License). Built
with SDL2 and SDL2_ttf (zlib license) and FreeType (FreeType License). License
texts are in `LICENSES/` and in the release zip.
