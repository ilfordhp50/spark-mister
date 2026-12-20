# Spark

A colorful, controller-friendly, games-first front end for
[MiSTer FPGA](https://github.com/MiSTer-devel). Turn it on, press A, and you're
back in your last game.

Spark runs on top of an **unmodified** MiSTer install: one small program in
`/media/fat/spark/` that draws its own 480p screen and asks MiSTer to load
games. MiSTer's own menu (F12) is still there in every game.

> Stages 1 and 2 are tested on a MiSTer. Stage 3 is in testing.
> See [SPARK.md](SPARK.md) for the plan.

## Features

- **Straight back to your games:** Continue playing on Home, Favorites, All
  games, a page per system, search (Start) and jumping by letter (L2/R2).
  Multi-disc games are listed once, and Spark asks which disc.
- **Box art and details:** covers with the region flag and the real cartridge
  or disc, plus year, genre, players and a description. You choose where they
  come from (libretro, ScreenScraper, TheGamesDB, Wikipedia or your Skraper
  lists), and Spark shows the source and how far along it is.
- **Make it yours:** five themes or your own colors, wallpapers behind the
  menus (everywhere, per screen or per system), text size, two Home layouts, game lists as names or
  covers, six ways to show your systems, and hiding the systems you don't use.
- **Screensaver:** slideshow, cover wall or clock. Press A to play the game it's
  showing.
- **Apps:** internet radio while you browse (1Retro cloud saves are coming).
- **Activity:** play time this week and all time, most played games and time
  per system.
- **Controllers:** set up any pad on screen, plus in-game hotkeys to save and
  load your place.
- **Upload page:** add or remove games, BIOS files and box art, download saves,
  and control the radio from a phone or computer.
- **Discord status:** shows the game you're playing, or the station you're
  listening to.
- **Updates** from Settings or update_all, and a safe mode that always gets you
  back to MiSTer's menu (hold B at the logo).

## Screenshots

Spark's real 640×480 screens, drawn by the program from a pretend SD card. The
covers are stand-ins made for the screenshots, so no real box art is copied
here; play history and game details are made up too.

| Home | Home, Hero layout |
| --- | --- |
| ![Home: Continue playing with box art, play time and when, then six buttons: All games, Systems, Activity, Favorites, Settings and Apps](docs/screenshots/home.png) | ![Hero Home: the last game played large with Play and Details, a row of recent games and the buttons underneath](docs/screenshots/home-hero.png) |
| **Game details** (Y on a game) | **Game lists as covers** |
| ![Super Metroid's details: box art with its cartridge, the facts, where they came from, and a description](docs/screenshots/details.png) | ![All games as a grid of covers, with the selected game's facts underneath](docs/screenshots/covers.png) |
| **Settings → Sources** | **Settings → Hide systems** |
| ![Sources: switches for box art from libretro and ScreenScraper, best guesses, details from libretro and TheGamesDB, and Wikipedia](docs/screenshots/sources.png) | ![Hide systems: a checklist of systems, each Shown or Hidden, with Genesis and Master System hidden](docs/screenshots/hide-systems.png) |
| **Radio** | **Apps** |
| ![Radio: a list of stations, and the one playing with the song, moving bars and the volume](docs/screenshots/radio.png) | ![Apps: Radio and 1Retro](docs/screenshots/apps.png) |
| **Your own wallpaper** | **Which disc?** |
| ![Home with a faint sunset picture behind the menus](docs/screenshots/home-wallpaper.png) | ![Final Fantasy VII: pick disc 1, 2 or 3, with the last one played marked](docs/screenshots/disc-picker.png) |

**Systems:** pick the look in Settings → Appearance. Here are Carousel,
Spotlight, Shelf and Stripes; Icons and List are the others.

![The Systems screen as a carousel, a list with a spotlight panel, a shelf of cards and colored stripes](docs/screenshots/systems-layouts.png)

**Screensaver:** while the radio plays, it shows the station and song too.

| Slideshow | Cover wall | Clock |
| --- | --- | --- |
| ![Screensaver slideshow: one game large over a soft glow of its colors](docs/screenshots/saver-slideshow.png) | ![Screensaver cover wall: dimmed covers in scrolling columns, one lit with its name](docs/screenshots/saver-wall.png) | ![Screensaver clock: the time and date with the last game played](docs/screenshots/saver-clock.png) |

**Themes:** Deep Ocean, Neon Arcade, Phosphor and Daylight (Midnight Amber is above).

![The Home screen in four other themes](docs/screenshots/themes.png)

<details>
<summary><b>More screenshots</b></summary>

| All games | One system |
| --- | --- |
| ![All games, with a system badge on each game and the selected game's box art](docs/screenshots/all-games.png) | ![Super Nintendo game list, with favorites marked](docs/screenshots/snes.png) |
| **Search** (Start) | **Jump by letter** (L2/R2) |
| ![Search: an on-screen keyboard with results as you type](docs/screenshots/search.png) | ![A game list jumping to the letter C, shown big for a moment](docs/screenshots/letters.png) |
| **Activity** | **Favorites** |
| ![Activity: play time this week and all time, most played games, the last 7 days and time per system](docs/screenshots/activity.png) | ![The Favorites list](docs/screenshots/favorites.png) |
| **Settings** | **Systems as icons** |
| ![Settings in seven groups: Appearance, Start-up, Controllers, Network, Library, Sources and System](docs/screenshots/settings.png) | ![Pick a console: a card with a picture for each system that has games](docs/screenshots/systems.png) |
| **Controller setup** | **Try it out** |
| ![Controller setup on a pad with sticks: buttons already set are green, R1 is being asked for](docs/screenshots/controller-setup.png) | ![Trying out the layout on a SNES-style pad, with the pressed button lit](docs/screenshots/controller-try.png) |
| **Settings → Network** | |
| ![Network: the upload page, ScreenScraper, Discord status and Radio during games, with live network activity](docs/screenshots/network.png) | |

</details>

## The upload page

Open the MiSTer's address in a browser on your phone or computer (Settings →
Network → Upload page shows it, with a PIN). From there you can add and remove
games, upload BIOS files and your own box art, download saves, play the radio,
see your activity and network speed, make your own theme and wallpapers, and sign in to ScreenScraper and
TheGamesDB. Those accounts are your own free ones, and they're saved only on
the MiSTer's SD card.

<details>
<summary><b>Upload page screenshots</b></summary>

| Home | Radio |
| --- | --- |
| ![Home: the last game played, the radio playing with Stop, the box for adding games, totals and the SD card](docs/screenshots/web-home.png) | ![Radio: the song and station playing on the TV with stop, previous, next, favorite and volume](docs/screenshots/web-radio.png) |
| **Your games** | **One system** |
| ![Your games: a card for each system, with its console picture and game count](docs/screenshots/web-systems.png) | ![A system's games as covers with an A–Z bar; tick several and remove them together](docs/screenshots/web-games.png) |
| **Game details** | **Network** |
| ![Game details: add a Skraper gamelist.xml for a system, and see how many games have details](docs/screenshots/web-details.png) | ![Network: live download and upload speed, a one-minute graph and a speed test](docs/screenshots/web-network.png) |
| **Saves and save states** | **Activity** |
| ![Saves and save states: download one, or all of them as a zip](docs/screenshots/web-saves.png) | ![Activity: play time by range, a 6-month day grid, most played and time per system](docs/screenshots/web-activity.png) |
| **Theme maker** | **Wallpapers** |
| ![Theme maker: four colors with a live preview of the Home screen](docs/screenshots/web-theme.png) | ![Wallpapers: where it shows, fit, zoom, how much it shows, and a preview behind a rough Home screen](docs/screenshots/web-wallpapers.png) |

</details>

## Try it

1. Get `spark-X.Y.Z-mister.zip` from the latest **Build** run (Actions tab) or a
   release, and unzip it at the root of the SD card.
2. On the MiSTer: F12 → Scripts → **spark**.
3. To start Spark at boot: F12 → Scripts → **spark_autostart** (run it again to
   turn it off). Press **B** while the logo shows to get the MiSTer menu instead.

Games are read from `/media/fat/games/<SYSTEM>` (zips included) and arcade
games from `/media/fat/_Arcade/*.mra`.

Step-by-step checks: [docs/testing-stage1.md](docs/testing-stage1.md).

## Discord status

Spark can show what you're playing in your Discord status, like
"Playing MiSTer FPGA · Super Metroid · Super Nintendo". A small helper runs on
your Windows PC and asks Spark what's playing; it never asks for your Discord
login.

<details>
<summary><b>Setting it up</b></summary>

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

</details>

## Build

<details>
<summary><b>Building Spark yourself</b></summary>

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

</details>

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
- The line art console pictures (Settings › Appearance › Console pictures ›
  Line art) are from MinUIfied-Console-Artworks, released under CC0 1.0.
  Spark recolors them to your theme.
- Console pictures in the Discord status come from this repository's
  `assets/consoles` folder.

## License

GPL-3.0-or-later. Fonts: Inter and Silkscreen (SIL Open Font License). Built
with SDL2 and SDL2_ttf (zlib license) and FreeType (FreeType License). License
texts are in `LICENSES/` and in the release zip.
