# Spark code review, 19 Dec 2026

Read-only when written. Findings 1–4 were fixed the same day (see each heading). About 18,800 lines of C++ plus the upload page.
I read the parts most likely to cause real trouble most closely: the upload page's
server, updates, anything that reads data from the internet, threads, and how the
game list is refreshed.

**Overall:** the code is in good shape. The upload page checks paths carefully,
long text is escaped on the web page, JSON from the internet has a depth limit,
files are mostly saved safely (write a new file, then rename), and the tests cover a
lot. There is one finding I'd fix before v0.3.0, and a handful of smaller ones.

---

## Fix before v0.3.0

### 1. Updates can be installed without checking GitHub's certificate (fixed)

`src/updates.cpp`, `fetch()`.

If curl can't check GitHub's security certificate (some MiSTer setups have no
certificate list), Spark tries again with checking turned off (`curl -k`). The code
comment says the MD5 sums still protect the files, but the MD5 sums come from the
same unchecked download. So someone on the same network (a hacked router, or a
public Wi-Fi) could serve a fake update, and Spark would install it and run it.

The same fallback is used for box art, game details and the ScreenScraper sign-in.
For pictures that's low risk, but the ScreenScraper password would also be sent
without a checked connection.

**Fix:** ship a certificate list with Spark (a single `cacert.pem` file in the zip,
about 200 KB, the same thing update_all uses) and pass it to curl with `--cacert`.
Then never use `-k` for updates and sign-ins. Box art can keep a fallback if you
like.

---

## Worth fixing soon

### 2. A game list can point at the wrong games after a rescan (fixed)

`src/app.cpp`, `tick()`, around line 750.

Spark waits to apply a new game list until no game list is on screen, but it only
looks at the screen on top. If a message is showing over a game list (for example
"Neo Geo needs a BIOS file"), and a game is uploaded or removed on the upload page at
that moment, the new list is applied underneath. When you press A to close the
message, the game list you return to can start the wrong game, or Spark can crash if
games were removed.

**Fix:** only apply the new list when no game list, search or game details screen is
anywhere in the stack, not just on top. Small change.

### 3. A huge picture could use up the MiSTer's memory (fixed)

`src/boxart.cpp`, around line 719.

Downloaded box art is opened without checking its size first. A broken or fake
picture that claims to be, say, 20,000 × 20,000 pixels would ask for over 1 GB of
memory, which the MiSTer doesn't have. Uploaded pictures are already checked
(4096 × 4096 at most), but downloaded ones aren't.

**Fix:** one line, `#define STBI_MAX_DIMENSIONS 4096` next to the other `STBI_`
settings.

### 4. The upload page PIN is short (fixed)

`src/web.cpp`, `load_pin()` and `serve()`.

The PIN is 4 digits. After 10 wrong tries Spark locks the page for a minute, so
guessing every PIN would take a device on your network up to about 15 hours. That
lock also locks *you* out while someone is guessing.

Fine for a home network, but worth improving: a 6-digit PIN, and a longer lock
after repeated failures.

---

## Small things

5. **(fixed)** **Two pictures uploaded at the same moment** share one temporary file
   (`boxart/upload.part`), so one could end up on the other game. Rare.
   `src/web.cpp`, `handle_art_upload`. Fix: use a numbered temporary file, like
   game uploads already do.
6. **(fixed)** **Zip files over 2 GB** aren't looked inside, because `zip_list` uses `fseek` and
   `ftell`, which stop at 2 GB on the MiSTer. Rare for game zips. `src/zip.cpp`.
   Fix: `fseeko` and `ftello`.
7. **(fixed: a lock shared with every program start)** **Changing the time zone** sets an environment variable while background
   downloads may be starting curl, which reads the same variables. In theory this
   can crash; in practice it's very unlikely. `src/app.cpp`, `apply_time_zone`.
   Fix: set it once at start-up, or pass the time zone directly.
8. **(fixed)** **Removing a Neo Geo romset folder** that has a folder inside it (some packs do)
   deletes the files but reports "Couldn't remove". This is from today's Neo Geo
   change. `src/web.cpp`, `remove_game`. Fix: remove the inner folders too.
9. **(fixed)** **`hotkeys.ini`** is saved straight over the old file, unlike Spark's other
   settings files. A power cut at the wrong moment could empty it. Fix: use the same
   `write_atomic` as `settings.ini`.
10. **The upload page uses plain HTTP**, so the PIN and the ScreenScraper password
    cross your network unencrypted. Normal for devices like this on a home network;
    just worth knowing.
11. **The ScreenScraper developer key** is built into the published releases, so
    anyone can read it from the program. Every front end that uses ScreenScraper
    works this way, and ScreenScraper expects it. Nothing to do.

---

## Splitting up `app.cpp`

**Done (19 Dec 2026).** `app.cpp` is now about 1,100 lines; the screens live in
`src/screens/*.cpp` (the upload-page code is `screens/web.cpp`), and the shared
constants and helpers are in `src/app_common.h`. All tests and the 12 pretend-MiSTer
scenarios pass unchanged. The plan as written:

`app.cpp` is 5,856 lines: every screen's drawing and button handling lives in one
file. It works, but it's slow to find things in, and every change rebuilds all of
it. A split that changes nothing on the TV:

| New file | What moves there |
| --- | --- |
| `app.cpp` | start-up, `tick()`, the screen stack, launching games and cores |
| `screens/home.cpp` | Home (Classic and Hero), Continue playing |
| `screens/lists.cpp` | game lists, covers, search, the disc picker |
| `screens/systems.cpp` | all six Systems layouts |
| `screens/settings.cpp` | Settings, Hide systems, Cores, Sources rows |
| `screens/controllers.cpp` | controller setup and hotkeys |
| `screens/details.cpp` | game details and the box art finder |
| `screens/apps.cpp` | Apps, Radio, Apps › Cores |
| `screens/saver.cpp` | the screensaver styles |
| `screens/activity.cpp` | Activity |
| `app_web.cpp` | everything that talks to the upload page |

Each file stays a part of the same `App` class, so it's a move, not a rewrite. The
existing tests and the pretend MiSTer would confirm nothing changed. It's about 2–3
hours, best done in one go with nothing else in flight.

---

## What I didn't cover

- I read the code; I didn't run any new tests or attacks against it.
- I skimmed rather than read every line of the screen drawing code, the Discord
  helper and the box art matching rules.
- Nothing here was checked on your MiSTer.
